#!/usr/bin/env python3
"""Run the portable C dirty planner on authenticated corpus image pairs.

Timing is HOST ONLY. Wire-time columns are analytical lower bounds; they are
not SPI measurements, panel refresh rates or predictions of a specific board.
"""
from __future__ import annotations
import argparse
import csv
import ctypes as ct
import hashlib
import json
from pathlib import Path
import platform
import statistics
import subprocess
import time


class Config(ct.Structure):
    _fields_ = [("width", ct.c_uint16), ("height", ct.c_uint16),
                ("tile_width", ct.c_uint16), ("tile_height", ct.c_uint16),
                ("mode", ct.c_int), ("requested_spi_hz", ct.c_uint32),
                ("region_setup_us", ct.c_uint32), ("adaptive_full", ct.c_bool)]


class Rect(ct.Structure):
    _fields_ = [("x", ct.c_uint16), ("y", ct.c_uint16), ("w", ct.c_uint16), ("h", ct.c_uint16)]


class Report(ct.Structure):
    _fields_ = [("changed_pixels", ct.c_uint32), ("transmitted_pixels", ct.c_uint32),
                ("command_bytes", ct.c_uint32), ("count", ct.c_size_t),
                ("fell_back_full", ct.c_bool), ("reference_missing", ct.c_bool),
                ("analytical_wire_ns", ct.c_uint64)]


def percentile(values: list[float], q: float) -> float:
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, max(0, int(q * len(ordered) + 0.999999999) - 1))]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--library", type=Path)
    parser.add_argument("--source-sha", default="uncommitted-host-experiment")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    display = Path(__file__).resolve().parents[1]
    library = args.library or args.output / ("dirty-planner.dll" if platform.system() == "Windows" else "dirty-planner.so")
    compile_command = None
    if not args.library:
        compile_command = [args.cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-shared"]
        if platform.system() != "Windows":
            compile_command.append("-fPIC")
        compile_command += [str(display / "dirty_regions.c"), "-o", str(library)]
        subprocess.run(compile_command, check=True, capture_output=True, text=True)
    lib = ct.CDLL(str(library.resolve()))
    fn = lib.gd_dirty_plan
    fn.argtypes = [ct.POINTER(Config), ct.c_void_p, ct.c_size_t, ct.c_void_p,
                   ct.c_size_t, ct.c_size_t, ct.POINTER(Rect), ct.c_size_t, ct.POINTER(Report)]
    fn.restype = ct.c_int
    manifest_blob = args.manifest.read_bytes()
    manifest = json.loads(manifest_blob)
    if manifest["schema"] != "espluster.graphics.corpus.v1":
        raise ValueError("unsupported corpus")
    rows = []
    modes = ("full", "scanlines", "tiles16", "merged_tiles16", "row_bounds")
    rects = (Rect * 512)()
    cache: dict[str, bytes] = {}
    for clip in manifest["clips"]:
        previous = None
        width, height = clip.get("width", manifest["width"]), clip.get("height", manifest["height"])
        for frame in clip["frames"]:
            digest = frame["sha256"]
            if digest not in cache:
                path = (args.manifest.parent / frame["rgb565_be_path"]).resolve()
                if not path.is_relative_to(args.manifest.parent.resolve()):
                    raise ValueError("asset escapes corpus")
                data = path.read_bytes()
                if hashlib.sha256(data).hexdigest() != digest or len(data) != width * height * 2:
                    raise ValueError("reference asset mismatch")
                cache[digest] = data
            current = ct.create_string_buffer(cache[digest])
            for mode, name in enumerate(modes):
                report = Report()
                config = Config(width, height, 16, 16, mode, 40000000, 0, True)
                start = time.perf_counter_ns()
                status = fn(ct.byref(config), previous, width * height * 2 if previous else 0,
                            current, width * height * 2, width * 2, rects, 512, ct.byref(report))
                elapsed = (time.perf_counter_ns() - start) / 1000
                if status:
                    raise RuntimeError(f"C planner refused authenticated frame: {status}")
                total_pixels = width * height
                if report.transmitted_pixels < report.changed_pixels or report.transmitted_pixels > total_pixels:
                    raise ValueError("coverage invariant failed")
                # Actual target windows when a selected 16-row staging profile
                # splits a larger offline rectangle. Pixel bytes do not change.
                band_windows = sum((rects[i].h + 15) // 16 for i in range(report.count))
                wire_bytes = report.transmitted_pixels * 2 + band_windows * 11
                rows.append({"clip_id": clip["clip_id"], "source_class": clip.get("source_class", "unspecified"),
                             "frame_index": frame["frame_index"], "reference_sha256": digest,
                             "mode": name, "first_frame": previous is None,
                             "changed_pixels": report.changed_pixels,
                             "transmitted_pixels": report.transmitted_pixels,
                             "changed_fraction": report.changed_pixels / total_pixels,
                             "transmitted_fraction": report.transmitted_pixels / total_pixels,
                             "planner_regions": report.count, "strip16_windows": band_windows,
                             "strip16_command_bytes": band_windows * 11,
                             "wire_bytes": wire_bytes, "analytical_wire_us_40MHz": wire_bytes * 8 / 40,
                             "analytical_wire_us_80MHz": wire_bytes * 8 / 80,
                             "full_fallback": bool(report.fell_back_full), "host_planning_us": elapsed})
            previous = current
    raw = args.output / "dirty-region-raw.csv"
    with raw.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0])); writer.writeheader(); writer.writerows(rows)
    groups = []
    for source in sorted({row["source_class"] for row in rows}):
        for name in modes:
            group = [row for row in rows if row["source_class"] == source and row["mode"] == name and not row["first_frame"]]
            if not group:
                continue
            groups.append({"source_class": source, "mode": name, "frame_pairs": len(group),
                           "changed_fraction_mean": statistics.mean(row["changed_fraction"] for row in group),
                           "transmitted_fraction_mean": statistics.mean(row["transmitted_fraction"] for row in group),
                           "transmitted_fraction_median": statistics.median(row["transmitted_fraction"] for row in group),
                           "strip16_windows_mean": statistics.mean(row["strip16_windows"] for row in group),
                           "wire_bytes_mean": statistics.mean(row["wire_bytes"] for row in group),
                           "full_fallbacks": sum(row["full_fallback"] for row in group),
                           "host_planning_median_us": statistics.median(row["host_planning_us"] for row in group),
                           "host_planning_p95_us": percentile([row["host_planning_us"] for row in group], .95),
                           "host_planning_p99_us": percentile([row["host_planning_us"] for row in group], .99),
                           "host_planning_max_us": max(row["host_planning_us"] for row in group)})
    receipt = {"schema": "espluster.graphics.dirty-analysis.v1", "measurement_class": "host_benchmark",
               "source_sha": args.source_sha, "physical_measurements": False, "optical_verified": False,
               "manifest_sha256": hashlib.sha256(manifest_blob).hexdigest(),
               "planner_source_sha256": hashlib.sha256((display / "dirty_regions.c").read_bytes()).hexdigest(),
               "header_sha256": hashlib.sha256((display / "gfx_display.h").read_bytes()).hexdigest(),
               "tool_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
               "compile_command": compile_command, "platform": platform.platform(), "python": platform.python_version(),
               "samples": len(rows), "raw_sha256": hashlib.sha256(raw.read_bytes()).hexdigest(),
               "wire_columns": "Analytical payload+address bytes only; no DMA/CPU/panel model. Partial updates are not fresh fullscreen transfer.",
               "host_timing_scope": "One C planner invocation per frame/mode with Python ctypes boundary; no board projection permitted.",
               "groups_excluding_first_frame": groups}
    (args.output / "dirty-region-summary.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(receipt, indent=2))


if __name__ == "__main__":
    main()
