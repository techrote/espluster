#!/usr/bin/env python3
"""Create immutable flash-resident clips for the standalone display lab.

No serial, flashing, network or hardware operation. All conversion is exact.
The corpus manifest and every RGB565 reference are authenticated before use.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "codecs"))
from codec_formats import CODECS, encode, decode  # noqa: E402


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def crc(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def exact_palette(frames: list[bytes]) -> tuple[bytes, list[bytes]]:
    colors = sorted({data[i:i + 2] for data in frames for i in range(0, len(data), 2)})
    if len(colors) > 256:
        raise ValueError(f"sequence needs {len(colors)} exact colors, INDEX8 refused")
    lookup = {color: i for i, color in enumerate(colors)}
    palette = b"".join(colors).ljust(512, b"\0")
    indices = [bytes(lookup[data[i:i + 2]] for i in range(0, len(data), 2)) for data in frames]
    for raw, indexed in zip(frames, indices):
        expanded = b"".join(palette[2 * i:2 * i + 2] for i in indexed)
        if expanded != raw:
            raise ValueError("internal exact palette reconstruction failed")
    return palette, indices


def record(clip_id: str, frames: list[bytes], pixel_format: str, codec: str,
           generator: str, source: str, manifest_hash: str,
           scene_generation: int, width: int, height: int) -> dict:
    if not re.fullmatch(r"[A-Za-z0-9_.:/-]{1,128}", clip_id):
        raise ValueError("clip identifier must be a short JSON-safe stable token")
    if not frames or len(frames) > 65535:
        raise ValueError("frame count must be 1..65535")
    if not 1 <= width <= 4096 or not 1 <= height <= 4096:
        raise ValueError("invalid image dimensions")
    if any(len(frame) != width * height * 2 for frame in frames):
        raise ValueError("RGB565 frame length mismatch")
    palette, decoded = exact_palette(frames) if pixel_format == "index8" else (b"", frames)
    encoded = [encode(codec, frame) for frame in decoded]
    for raw, packed in zip(decoded, encoded):
        if decode(codec, packed, len(raw)) != raw:
            raise ValueError("encoded frame failed independent host decode")
    offsets: list[int] = []
    cursor = 0
    for data in encoded:
        offsets.append(cursor)
        cursor += len(data)
    if cursor > 0xFFFFFFFF:
        raise ValueError("ROM clip exceeds 32-bit offset contract")
    return {
        "id": f"{clip_id}/{pixel_format}/{codec}", "generator": generator,
        "source": source, "manifest_sha256": manifest_hash,
        "width": width, "height": height, "format": 2 if palette else 1,
        "codec": CODECS[codec], "codec_name": codec,
        "scene_generation": scene_generation & 0xFFFFFFFF or 1,
        "palette_generation": crc(palette) or 1 if palette else 0,
        "decoded_frame_bytes": len(decoded[0]), "palette": palette,
        "payload": b"".join(encoded), "offsets": offsets,
        "lengths": [len(data) for data in encoded],
        "reference_crc32": [crc(frame) for frame in frames],
        "decoded_crc32": [crc(frame) for frame in decoded],
        "changed_pixels_from_previous": [sum(frame[j:j + 2] != frames[i - 1][j:j + 2]
                                             for j in range(0, len(frame), 2))
                                         for i, frame in enumerate(frames)],
        "reference_sha256": [sha(frame) for frame in frames],
        "decoded_sha256": [sha(frame) for frame in decoded],
    }


def builtin_records() -> list[dict]:
    # Explicit synthetic controls. Panels contain changing bars, glyph-like
    # geometry and particles; noise defeats temporal/compression assumptions.
    palette = b"".join((((i & 0xE0) << 8) | ((i & 0x1C) << 6) |
                         ((i & 0x03) << 3) | (i & 0x03)).to_bytes(2, "big") for i in range(256))
    panels: list[bytes] = []
    noise: list[bytes] = []
    for f in range(3):
        pixels = bytearray(320 * 240)
        entropy = bytearray(len(pixels))
        state = (0xD1B54A35 ^ (f * 0x9E3779B9)) & 0xFFFFFFFF
        for y in range(240):
            for x in range(320):
                i = y * 320 + x
                cell = 1 + ((x // 40 + 8 * (y // 40)) * 5) % 220
                if x % 40 in (0, 1) or y % 40 in (0, 1):
                    cell = 240
                if 20 < y < 35 and 10 < x < 30 + f * 60:
                    cell = 224
                if (x - 40 - f * 18) ** 2 + (y - 140) ** 2 < 18 ** 2:
                    cell = 252
                if (x + 3 * y + f * 17) % 173 == 0:
                    cell = 255
                pixels[i] = cell
                state ^= (state << 13) & 0xFFFFFFFF
                state ^= state >> 17
                state ^= (state << 5) & 0xFFFFFFFF
                entropy[i] = state & 0xFF
        panels.append(b"".join(palette[2 * i:2 * i + 2] for i in pixels))
        noise.append(b"".join(palette[2 * i:2 * i + 2] for i in entropy))
    identity = sha(Path(__file__).read_bytes())
    records = [record("builtin-panels", panels, "index8", codec,
                      identity, "espluster-original-synthetic-control", "builtin", 1, 320, 240)
               for codec in ("raw", "rle8", "packbits", "lz4_block")]
    records.append(record("builtin-panels", panels, "rgb565_be", "raw", identity,
                          "espluster-original-synthetic-control", "builtin", 1, 320, 240))
    records.append(record("builtin-high-entropy", noise, "index8", "raw", identity,
                          "espluster-original-synthetic-control", "builtin", 2, 320, 240))
    return records


def authenticated_asset(root: Path, relative: str, expected_sha: str) -> bytes:
    target = (root / relative).resolve()
    if not target.is_relative_to(root.resolve()):
        raise ValueError("asset path escapes manifest directory")
    data = target.read_bytes()
    if sha(data) != expected_sha:
        raise ValueError(f"reference SHA256 mismatch: {relative}")
    return data


def corpus_records(args: argparse.Namespace) -> list[dict]:
    blob = args.manifest.read_bytes()
    manifest = json.loads(blob)
    if manifest.get("schema") != "espluster.graphics.corpus.v1":
        raise ValueError("unsupported corpus schema")
    records: list[dict] = []
    for clip_id in args.clip:
        matches = [clip for clip in manifest["clips"] if clip["clip_id"] == clip_id]
        if len(matches) != 1:
            raise ValueError(f"clip must resolve uniquely: {clip_id}")
        clip = matches[0]
        chosen = clip["frames"][:args.frames] if args.frames else clip["frames"]
        frames = []
        for frame in chosen:
            raw = authenticated_asset(args.manifest.parent, frame["rgb565_be_path"], frame["sha256"])
            if f"{crc(raw):08x}" != str(frame["crc32"]).lower().removeprefix("0x"):
                raise ValueError("reference CRC32 mismatch")
            frames.append(raw)
        source = json.dumps(manifest.get("source_pins", {}), sort_keys=True, separators=(",", ":"))
        scene_gen = int(str(clip["scene_generation"])) if str(clip["scene_generation"]).isdigit() else crc(str(clip["scene_generation"]).encode())
        for codec in args.codec:
            records.append(record(clip_id, frames, args.format, codec,
                                  sha(Path(__file__).read_bytes()), source, sha(blob), scene_gen,
                                  clip.get("width", manifest["width"]), clip.get("height", manifest["height"])))
    return records


def array(name: str, data: bytes | list[int], ctype: str) -> str:
    values = [f"0x{x:02x}" for x in data] if ctype == "uint8_t" else [f"UINT32_C({x})" for x in data]
    rows = [", ".join(values[i:i + 16]) for i in range(0, len(values), 16)]
    return f"static const {ctype} {name}[] = {{\n    " + ",\n    ".join(rows) + "\n};\n"


def write_header(records: list[dict], path: Path) -> dict:
    parts = ["/* Generated by display/tools/embed_clip.py; exact representations only. */\n",
             '#include "rom_clip.h"\n']
    for n, item in enumerate(records):
        name = f"gd_rom_{n}"
        parts.append(array(name + "_payload", item["payload"], "uint8_t"))
        if item["palette"]:
            parts.append(array(name + "_palette", item["palette"], "uint8_t"))
        for field in ("offsets", "lengths", "reference_crc32", "decoded_crc32", "changed_pixels_from_previous"):
            parts.append(array(name + "_" + field, item[field], "uint32_t"))
    parts.append("static const gd_rom_clip gd_rom_clips[] = {\n")
    for n, item in enumerate(records):
        name = f"gd_rom_{n}"
        strings = ", ".join(json.dumps(item[key], ensure_ascii=True) for key in ("id", "generator", "source", "manifest_sha256"))
        palette = name + "_palette" if item["palette"] else "NULL"
        parts.append(f"  {{{strings}, {item['width']}, {item['height']}, {len(item['offsets'])}, {item['format']}, {item['codec']},\n"
                     f"   UINT32_C({item['scene_generation']}), UINT32_C({item['palette_generation']}), {item['decoded_frame_bytes']},\n"
                     f"   {palette}, {name}_payload, sizeof({name}_payload), {name}_offsets, {name}_lengths, {name}_reference_crc32, {name}_decoded_crc32, {name}_changed_pixels_from_previous}},\n")
    parts.append("};\n#define GD_ROM_CLIP_COUNT (sizeof(gd_rom_clips) / sizeof(gd_rom_clips[0]))\n")
    path.parent.mkdir(parents=True, exist_ok=True)
    blob = "".join(parts).encode()
    path.write_bytes(blob)
    receipt = {"schema": "espluster.graphics.rom-clips.v1", "measurement_class": "host_functional",
               "header_sha256": sha(blob), "header": path.name, "physical_measurements": False,
               "generator_sha256": sha(Path(__file__).read_bytes()),
               "records": [{key: value for key, value in item.items() if key not in ("payload", "palette")}
                           | {"payload_bytes": len(item["payload"]), "payload_sha256": sha(item["payload"]),
                              "palette_bytes": len(item["palette"]), "palette_sha256": sha(item["palette"])} for item in records]}
    path.with_suffix(path.suffix + ".json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    return receipt


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--clip", action="append", default=[])
    parser.add_argument("--frames", type=int, default=0)
    parser.add_argument("--format", choices=("rgb565_be", "index8"), default="index8")
    parser.add_argument("--codec", action="append", choices=tuple(k for k in CODECS if k != "xor_packbits"))
    parser.add_argument("--builtin", action="store_true")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.frames < 0:
        parser.error("--frames cannot be negative")
    args.codec = args.codec or ["raw"]
    if args.builtin:
        if args.manifest or args.clip:
            parser.error("--builtin is independent of --manifest/--clip")
        records = builtin_records()
    else:
        if not args.manifest or not args.clip:
            parser.error("provide --builtin or --manifest and one or more --clip")
        records = corpus_records(args)
    receipt = write_header(records, args.output)
    print(json.dumps({"header": str(args.output), "sha256": receipt["header_sha256"],
                      "clips": len(records), "payload_bytes": sum(len(item["payload"]) for item in records),
                      "physical_measurements": False}))


if __name__ == "__main__":
    main()
