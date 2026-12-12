#!/usr/bin/env python3
"""Exact codec qualification and corpus comparison; all timings are HOST ONLY."""
from __future__ import annotations

import argparse
import csv
import ctypes
import ctypes.util
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import random
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import zlib

from codec_formats import (CODECS, decode, encode, exact_index8, expand_index8,
                           half_resolution, identity, rgb121_index4, rgb332, visual_error)

HERE = Path(__file__).resolve().parent


class PreparedDecode:
    def __init__(self, library, codec, compressed, expected, previous=None):
        self.library = library
        self.codec = CODECS[codec]
        self.source = ctypes.create_string_buffer(compressed)
        self.source_bytes = len(compressed)
        self.output = ctypes.create_string_buffer(max(1, expected))
        self.expected = expected
        self.previous = ctypes.create_string_buffer(previous) if previous is not None else None
        self.previous_bytes = len(previous) if previous is not None else 0
        self.written = ctypes.c_size_t()

    def run(self):
        status = self.library.gfx_codec_decode(self.codec, self.source, self.source_bytes,
            self.output, self.expected, self.expected, self.previous, self.previous_bytes,
            ctypes.byref(self.written))
        if status or self.written.value != self.expected:
            raise ValueError(f"C decoder refused codec={self.codec}, status={status}, written={self.written.value}")

    def bytes(self):
        return self.output.raw[:self.expected]


def load_library(path: Path | None, build_dir: Path):
    if path is None:
        compiler = shutil.which(os.environ.get("CC", "cc")) or shutil.which("gcc")
        if not compiler:
            raise RuntimeError("C compiler unavailable. Build gfx_codecs shared library with supplied CMake or pass --library PATH. This tool will not substitute Python timing for C timing.")
        build_dir.mkdir(parents=True, exist_ok=True)
        path = build_dir / ("gfx_codecs.dll" if os.name == "nt" else "libgfx_codecs.so")
        command = [compiler, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-shared"]
        if os.name != "nt":
            command.append("-fPIC")
        command.extend([str(HERE / "gfx_codecs.c"), "-o", str(path)])
        subprocess.run(command, check=True)
        receipt = {"command": command, "compiler": subprocess.run([compiler, "--version"], capture_output=True, text=True, check=True).stdout.splitlines()[0]}
    else:
        receipt = {"provided_library": str(path)}
    library = ctypes.CDLL(str(path.resolve()))
    library.gfx_codec_decode.argtypes = [ctypes.c_uint, ctypes.c_void_p, ctypes.c_size_t,
        ctypes.c_void_p, ctypes.c_size_t, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t)]
    library.gfx_codec_decode.restype = ctypes.c_int
    receipt.update(library_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                   source_sha256=hashlib.sha256((HERE / "gfx_codecs.c").read_bytes()).hexdigest())
    return library, receipt


def percentile(values, percent):
    return sorted(values)[max(0, math.ceil(len(values) * percent / 100) - 1)] if values else None


def describe(values):
    return {"count": len(values), "median": statistics.median(values) if values else None,
            "p95": percentile(values, 95), "p99": percentile(values, 99),
            "maximum": max(values) if values else None}


def safe_asset(base: Path, value: str) -> Path:
    p = (base / value).resolve()
    if not p.is_relative_to(base.resolve()):
        raise ValueError(f"asset path escapes corpus: {value}")
    return p


def verify_asset(base, value, digest=None, expected_bytes=None):
    data = safe_asset(base, value).read_bytes()
    if digest is not None and hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"asset hash mismatch: {value}")
    if expected_bytes is not None and len(data) != expected_bytes:
        raise ValueError(f"asset size mismatch: {value}")
    return data


def interop(args):
    library, receipt = load_library(args.library, args.output / "build")
    found = ctypes.util.find_library("lz4")
    if not found:
        raise RuntimeError("liblz4 required for independent interoperability tests; not found")
    lib = ctypes.CDLL(found)
    lib.LZ4_compressBound.argtypes = [ctypes.c_int]
    lib.LZ4_compressBound.restype = ctypes.c_int
    lib.LZ4_compress_default.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    lib.LZ4_compress_default.restype = ctypes.c_int
    lib.LZ4_decompress_safe.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    lib.LZ4_decompress_safe.restype = ctypes.c_int
    lib.LZ4_versionString.restype = ctypes.c_char_p
    rng = random.Random(0x1937AB41)
    cases = 0
    for n in [0, 1, 4, 5, 11, 12, 13, 16, 31, 64, 255, 256, 1024, 65536, 153600]:
        for kind in range(5):
            if kind == 0:
                data = bytes([0x52]) * n
            elif kind == 1:
                data = bytes(rng.randrange(256) for _ in range(n))
            elif kind == 2:
                data = bytes(i % 251 for i in range(n))
            elif kind == 3:
                data = bytes((i // 67) % 256 for i in range(n))
            else:
                data = bytes(rng.randrange(4) for _ in range(n))
            ours = encode("lz4_block", data)
            dst = ctypes.create_string_buffer(max(1, n))
            result = lib.LZ4_decompress_safe(ours, dst, len(ours), n)
            if result != n or dst.raw[:n] != data:
                raise AssertionError("independent liblz4 rejected our encoded data")
            bound = lib.LZ4_compressBound(n)
            enc = ctypes.create_string_buffer(bound)
            count = lib.LZ4_compress_default(data, enc, n, bound)
            if count <= 0:
                raise AssertionError("liblz4 encoder failed")
            prepared = PreparedDecode(library, "lz4_block", enc.raw[:count], n)
            prepared.run()
            if prepared.bytes() != data or decode("lz4_block", enc.raw[:count], n) != data:
                raise AssertionError("our decoder disagreed with liblz4")
            for codec in ("raw", "rle8", "rle16", "packbits", "xor_packbits"):
                if codec == "rle16" and n % 2:
                    continue
                previous = bytes((x ^ (i % 97 == 0)) for i, x in enumerate(data)) if codec == "xor_packbits" else None
                packed = encode(codec, data, previous)
                prepared = PreparedDecode(library, codec, packed, n, previous)
                prepared.run()
                if prepared.bytes() != data:
                    raise AssertionError(f"Python encoder / C decoder mismatch: {codec}")
            cases += 1
    report = {"suite": "gfx-codec-independent-interop", "status": "pass",
              "measurement_class": "host_functional", "source_cases": cases,
              "lz4_library": found, "lz4_version": lib.LZ4_versionString().decode(),
              "directions": ["Python encoder -> independent liblz4 decoder", "independent liblz4 encoder -> C decoder and Python decoder", "Python baseline encoders -> C decoder"],
              "seed": "1937ab41", "build": receipt}
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "interop.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


def comparisons(args):
    manifest_bytes = args.manifest.read_bytes()
    manifest = json.loads(manifest_bytes)
    if manifest.get("schema") != "espluster.graphics.corpus.v1":
        raise ValueError("unknown corpus manifest schema")
    args.output.mkdir(parents=True, exist_ok=True)
    library, receipt = load_library(args.library, args.output / "build")
    base = args.manifest.parent
    frame_rows = []
    raw_samples = []
    loss_rows = []
    aggregate = {}
    completed = 0
    for clip in manifest["clips"]:
        width, height = clip.get("width", manifest["width"]), clip.get("height", manifest["height"])
        previous_by_format = {}
        previous_palette = None
        palette_seen = set()
        frames = clip["frames"][:args.max_frames_per_clip or None]
        for frame_position, frame in enumerate(frames):
            ref = verify_asset(base, frame["rgb565_be_path"], frame["sha256"], width * height * 2)
            if f"{zlib.crc32(ref):08x}" != frame["crc32"].lower().removeprefix("0x"):
                raise ValueError("reference CRC mismatch")
            formats = [("RGB565_BE", ref, None, None)]
            if "index8_path" in frame:
                indexed = verify_asset(base, frame["index8_path"], frame.get("index8_sha256"), width * height)
                palette = verify_asset(base, frame["palette_path"], frame.get("palette_sha256"), 512)
                if expand_index8(indexed, palette) != ref:
                    raise ValueError("claimed exact INDEX8 differs from canonical reference")
                pal_id = hashlib.sha256(palette).hexdigest()
                formats.append(("INDEX8", indexed, palette, pal_id))
            else:
                exact = exact_index8(ref)
                if exact is not None:
                    indexed, palette = exact
                    pal_id = hashlib.sha256(palette).hexdigest()
                    formats.append(("INDEX8", indexed, palette, pal_id))
            variants = []
            for fmt, source, palette, pal_id in formats:
                prev = previous_by_format.get(fmt)
                new_palette = pal_id is not None and pal_id not in palette_seen
                for requested in CODECS:
                    if requested == "rle16" and fmt == "INDEX8":
                        continue
                    actual = requested
                    reason = None
                    if requested == "xor_packbits" and (prev is None or frame_position % args.keyframe_interval == 0 or (fmt == "INDEX8" and pal_id != previous_palette)):
                        actual = "raw"
                        reason = "periodic_or_palette_keyframe"
                    prior = prev if actual == "xor_packbits" else None
                    start = time.perf_counter_ns()
                    compressed = encode(actual, source, prior)
                    encode_ns = time.perf_counter_ns() - start
                    prepared = PreparedDecode(library, actual, compressed, len(source), prior)
                    prepared.run()
                    if prepared.bytes() != source:
                        raise AssertionError(f"{clip['clip_id']} {frame_position} {fmt} {requested} exact decode mismatch")
                    for _ in range(args.warmup):
                        prepared.run()
                    variants.append({"format": fmt, "codec": requested, "actual_codec": actual,
                        "fallback": reason, "source_bytes": len(source), "compressed": compressed,
                        "palette_bytes_new": len(palette) if new_palette else 0,
                        "palette_sha256": pal_id, "prepared": prepared, "encode_ns": encode_ns,
                        "working_bytes": len(source) + len(compressed) + (len(source) if prior is not None else 0) + (512 if palette else 0),
                        "samples": []})
                previous_by_format[fmt] = source
                if pal_id:
                    palette_seen.add(pal_id)
                    previous_palette = pal_id
            for repeat in range(args.repeats):
                ordered = variants if (repeat + frame_position) % 2 == 0 else list(reversed(variants))
                for order, variant in enumerate(ordered):
                    start = time.perf_counter_ns()
                    variant["prepared"].run()
                    elapsed = time.perf_counter_ns() - start
                    variant["samples"].append(elapsed)
                    raw_samples.append({"clip_id": clip["clip_id"], "frame_index": frame["frame_index"],
                        "format": variant["format"], "codec": variant["codec"], "actual_codec": variant["actual_codec"],
                        "repeat": repeat, "order": order, "decode_ns": elapsed, "measurement_class": "host_benchmark"})
            for variant in variants:
                packed_bytes = len(variant["compressed"])
                row = {"clip_id": clip["clip_id"], "source_class": clip.get("source_class", "unknown"),
                    "frame_index": frame["frame_index"], "timestamp_us": frame["timestamp_us"],
                    "reference_sha256": frame["sha256"], "format": variant["format"], "codec": variant["codec"],
                    "actual_codec": variant["actual_codec"], "fallback": variant["fallback"],
                    "representation_bytes": variant["source_bytes"], "encoded_bytes": packed_bytes,
                    "new_palette_bytes": variant["palette_bytes_new"], "container_bytes": 0,
                    "encoded_sha256": hashlib.sha256(variant["compressed"]).hexdigest(),
                    "reference_display_bytes": len(ref), "encode_python_ns": variant["encode_ns"],
                    "decode_c_ns_median": statistics.median(variant["samples"]),
                    "decode_c_ns_maximum": max(variant["samples"]), "decoder_buffer_requirement_bytes": variant["working_bytes"],
                    "exact_display_match": True, "measurement_class": "host_benchmark"}
                frame_rows.append(row)
                key = (clip["clip_id"], variant["format"], variant["codec"])
                entry = aggregate.setdefault(key, {"clip_id": key[0], "source_class": clip.get("source_class", "unknown"),
                    "format": key[1], "codec": key[2], "frame_count": 0, "encoded_bytes": 0, "palette_bytes": 0,
                    "reference_display_bytes": 0, "representation_bytes": 0, "decode_samples_ns": [], "encode_samples_ns": [],
                    "peak_decoder_buffer_requirement_bytes": 0, "keyframes": 0})
                entry["frame_count"] += 1
                entry["encoded_bytes"] += packed_bytes
                entry["palette_bytes"] += variant["palette_bytes_new"]
                entry["reference_display_bytes"] += len(ref)
                entry["representation_bytes"] += variant["source_bytes"]
                entry["decode_samples_ns"].extend(variant["samples"])
                entry["encode_samples_ns"].append(variant["encode_ns"])
                entry["peak_decoder_buffer_requirement_bytes"] = max(entry["peak_decoder_buffer_requirement_bytes"], variant["working_bytes"])
                entry["keyframes"] += variant["fallback"] is not None
            # Representative registered lossy comparisons are separate from exact timings.
            if args.lossy and frame_position == len(frames) // 2:
                lossy = []
                packed, restored = rgb332(ref)
                lossy.append(("RGB332", packed, b"", restored))
                for dither in (False, True):
                    packed, pal, restored = rgb121_index4(ref, width, dither)
                    lossy.append(("INDEX4_RGB121" + ("_ordered_dither" if dither else ""), packed, pal, restored))
                if width % 2 == 0 and height % 2 == 0:
                    packed, restored = half_resolution(ref, width, height)
                    lossy.append(("half_resolution_nearest", packed, b"", restored))
                for name, packed, pal, restored in lossy:
                    asset = args.output / "lossy" / clip["clip_id"]
                    asset.mkdir(parents=True, exist_ok=True)
                    (asset / (name + ".rgb565")).write_bytes(restored)
                    loss_rows.append({"clip_id": clip["clip_id"], "frame_index": frame["frame_index"],
                        "reference_sha256": frame["sha256"], "candidate_sha256": hashlib.sha256(restored).hexdigest(),
                        "representation": name, "encoded_bytes": len(packed), "palette_bytes": len(pal),
                        "candidate_path": str((asset / (name + ".rgb565")).relative_to(args.output)),
                        "visual_error": visual_error(ref, restored), "target_decoder_qualified": False,
                        "measurement_class": "host_functional"})
            completed += 1
        print(json.dumps({"progress": clip["clip_id"], "frames_compared": completed}), flush=True)
    entries = []
    for entry in aggregate.values():
        entry["decode_c_ns"] = describe(entry.pop("decode_samples_ns"))
        entry["encode_python_ns"] = describe(entry.pop("encode_samples_ns"))
        total = entry["encoded_bytes"] + entry["palette_bytes"]
        entry["total_payload_bytes"] = total
        entry["bytes_per_frame"] = total / entry["frame_count"]
        entry["ratio_vs_raw_rgb565"] = entry["reference_display_bytes"] / total
        entry["ratio_vs_representation"] = entry["representation_bytes"] / total
        entry["random_access"] = "decode from previous keyframe, <= keyframe_interval-1 deltas" if entry["codec"] == "xor_packbits" else "independent frame"
        entry["reverse_playback"] = "keyframe replay or additional decoded cache" if entry["codec"] == "xor_packbits" else "independent frame"
        entries.append(entry)
    def write_csv(path, rows):
        if rows:
            with path.open("w", newline="", encoding="utf-8") as f:
                writer = csv.DictWriter(f, fieldnames=list(rows[0]))
                writer.writeheader()
                writer.writerows(rows)
    write_csv(args.output / "frames.csv", frame_rows)
    write_csv(args.output / "raw-decode-samples.csv", raw_samples)
    report = {"schema": "espluster.graphics.codecs.v1", "measurement_class": "host_benchmark",
        "physical_measurements": False, "corpus_manifest_sha256": hashlib.sha256(manifest_bytes).hexdigest(),
        "source_pins": manifest.get("source_pins"), "host": {"platform": platform.platform(), "machine": platform.machine(), "python": sys.version},
        "build": receipt, "warmup": args.warmup, "repeats": args.repeats, "alternating_variant_order": True,
        "keyframe_interval": args.keyframe_interval, "frames_compared": completed, "exact_decodes_verified": len(frame_rows),
        "raw_timed_samples": len(raw_samples), "container_overhead_included": False,
        "timing_scope": "C block decode including ctypes call overhead; allocation, CRC, palette expansion and display excluded. Encoding is Python host implementation.",
        "entries": entries}
    (args.output / "comparison.json").write_text(json.dumps(report, indent=2) + "\n")
    (args.output / "lossy-comparison.json").write_text(json.dumps({"sampling": "one midpoint frame per clip", "entries": loss_rows}, indent=2) + "\n")
    print(json.dumps({"status": "pass", "frames": completed, "exact_decodes": len(frame_rows), "raw_samples": len(raw_samples), "output": str(args.output)}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest="command", required=True)
    check = subs.add_parser("interop", help="independent liblz4 and Python/C interoperability")
    check.add_argument("--library", type=Path)
    check.add_argument("--output", type=Path, default=Path("build/gfx-codec-interop"))
    compare = subs.add_parser("compare", help="compare every clip in a generated corpus manifest")
    compare.add_argument("manifest", type=Path)
    compare.add_argument("--output", type=Path, default=Path("build/gfx-codec-comparison"))
    compare.add_argument("--library", type=Path)
    compare.add_argument("--repeats", type=int, default=3)
    compare.add_argument("--warmup", type=int, default=2)
    compare.add_argument("--keyframe-interval", type=int, default=20)
    compare.add_argument("--max-frames-per-clip", type=int, default=0)
    compare.add_argument("--lossy", action="store_true")
    args = parser.parse_args()
    if args.command == "compare":
        if not 1 <= args.repeats <= 100 or not 0 <= args.warmup <= 100 or not 1 <= args.keyframe_interval <= 300 or args.max_frames_per_clip < 0:
            parser.error("invalid bounded measurement parameters")
        comparisons(args)
    else:
        interop(args)


if __name__ == "__main__":
    main()
