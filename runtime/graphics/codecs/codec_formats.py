"""Deterministic host reference codecs and representations (stdlib only).

The C target decoder is independently exercised by codec_lab.py. Timing these
Python functions establishes only host-tool cost; it never estimates MCU speed.
"""
from __future__ import annotations

import hashlib
import struct
import zlib

CODECS = {"raw": 0, "rle8": 1, "rle16": 2, "packbits": 3,
          "lz4_block": 4, "xor_packbits": 5}


def packbits_encode(data: bytes) -> bytes:
    out = bytearray()
    pos = 0
    while pos < len(data):
        run = 1
        while run < 128 and pos + run < len(data) and data[pos + run] == data[pos]:
            run += 1
        if run >= 3:
            out.extend((257 - run, data[pos]))
            pos += run
        else:
            start = pos
            pos += run
            while pos < len(data) and pos - start < 128:
                run = 1
                while run < 3 and pos + run < len(data) and data[pos + run] == data[pos]:
                    run += 1
                if run >= 3:
                    break
                pos += min(run, 128 - (pos - start))
            out.append(pos - start - 1)
            out.extend(data[start:pos])
    return bytes(out)


def packbits_decode(data: bytes, expected: int) -> bytes:
    out = bytearray()
    pos = 0
    while pos < len(data):
        tag = data[pos]
        pos += 1
        if tag == 128:
            raise ValueError("PackBits NOP refused")
        count = tag + 1 if tag < 128 else 257 - tag
        if count > expected - len(out):
            raise ValueError("PackBits output overflow")
        if tag < 128:
            if pos + count > len(data):
                raise ValueError("truncated PackBits literal")
            out.extend(data[pos:pos + count])
            pos += count
        else:
            if pos == len(data):
                raise ValueError("truncated PackBits run")
            out.extend(bytes((data[pos],)) * count)
            pos += 1
    if len(out) != expected:
        raise ValueError("PackBits exact output length mismatch")
    return bytes(out)


def rle_encode(data: bytes, unit: int = 1) -> bytes:
    if unit not in (1, 2) or len(data) % unit:
        raise ValueError("invalid RLE unit or data size")
    out = bytearray()
    pos = 0
    while pos < len(data):
        value = data[pos:pos + unit]
        run = 1
        while run < 255 and pos + run * unit < len(data) and data[pos + run * unit:pos + (run + 1) * unit] == value:
            run += 1
        out.append(run)
        out.extend(value)
        pos += run * unit
    return bytes(out)


def rle_decode(data: bytes, expected: int, unit: int = 1) -> bytes:
    if unit not in (1, 2) or expected % unit or len(data) % (unit + 1):
        raise ValueError("invalid RLE extent")
    out = bytearray()
    for pos in range(0, len(data), unit + 1):
        run = data[pos]
        if run == 0 or run * unit > expected - len(out):
            raise ValueError("invalid RLE run")
        out.extend(data[pos + 1:pos + 1 + unit] * run)
    if len(out) != expected:
        raise ValueError("RLE exact output length mismatch")
    return bytes(out)


def _length_extra(out: bytearray, length: int) -> None:
    while length >= 255:
        out.append(255)
        length -= 255
    out.append(length)


def lz4_encode(data: bytes) -> bytes:
    """Small deterministic greedy block encoder; no framed-file headers.

    Last five bytes are literals, last match starts >=12 bytes before block end.
    Its compression speed is not intended to compete with liblz4.
    """
    out = bytearray()
    previous: dict[bytes, int] = {}
    anchor = pos = 0
    limit = len(data) - 12
    while pos <= limit:
        key = data[pos:pos + 4]
        back = previous.get(key)
        previous[key] = pos
        if back is None or not 0 < pos - back <= 65535:
            pos += 1
            continue
        end = pos + 4
        maximum = len(data) - 5
        while end < maximum and data[end] == data[back + end - pos]:
            end += 1
        literals = pos - anchor
        match = end - pos
        out.append((min(literals, 15) << 4) | min(match - 4, 15))
        if literals >= 15:
            _length_extra(out, literals - 15)
        out.extend(data[anchor:pos])
        out.extend(struct.pack("<H", pos - back))
        if match >= 19:
            _length_extra(out, match - 19)
        # Update only a bounded subset; deterministic compression quality tradeoff.
        for at in range(pos + 1, min(end, pos + 16)):
            previous[data[at:at + 4]] = at
        pos = anchor = end
    literals = len(data) - anchor
    out.append(min(literals, 15) << 4)
    if literals >= 15:
        _length_extra(out, literals - 15)
    out.extend(data[anchor:])
    return bytes(out)


def lz4_decode(data: bytes, expected: int) -> bytes:
    out = bytearray()
    pos = 0
    last_match: int | None = None
    while pos < len(data):
        token = data[pos]
        pos += 1
        literals = token >> 4
        if literals == 15:
            while True:
                if pos == len(data):
                    raise ValueError("truncated LZ4 literal length")
                extra = data[pos]
                pos += 1
                literals += extra
                if literals > expected - len(out):
                    raise ValueError("LZ4 output overflow")
                if extra < 255:
                    break
        if literals > expected - len(out) or pos + literals > len(data):
            raise ValueError("invalid LZ4 literals")
        out.extend(data[pos:pos + literals])
        pos += literals
        if pos == len(data):
            if token & 15 or len(out) != expected:
                raise ValueError("invalid LZ4 final sequence")
            if last_match is not None and (literals < 5 or expected - last_match < 12):
                raise ValueError("invalid LZ4 tail constraints")
            return bytes(out)
        if pos + 2 > len(data):
            raise ValueError("truncated LZ4 offset")
        distance = int.from_bytes(data[pos:pos + 2], "little")
        pos += 2
        if not 0 < distance <= len(out):
            raise ValueError("invalid LZ4 offset")
        match = (token & 15) + 4
        if token & 15 == 15:
            while True:
                if pos == len(data):
                    raise ValueError("truncated LZ4 match length")
                extra = data[pos]
                pos += 1
                match += extra
                if match > expected - len(out):
                    raise ValueError("LZ4 match overflow")
                if extra < 255:
                    break
        if match > expected - len(out):
            raise ValueError("LZ4 match overflow")
        last_match = len(out)
        for _ in range(match):
            out.append(out[-distance])
    raise ValueError("missing LZ4 final sequence")


def encode(codec: str, data: bytes, previous: bytes | None = None) -> bytes:
    if codec == "raw":
        return bytes(data)
    if codec == "rle8":
        return rle_encode(data)
    if codec == "rle16":
        return rle_encode(data, 2)
    if codec == "packbits":
        return packbits_encode(data)
    if codec == "lz4_block":
        return lz4_encode(data)
    if codec == "xor_packbits":
        if previous is None or len(previous) != len(data):
            raise ValueError("exact previous frame required")
        return packbits_encode(bytes(a ^ b for a, b in zip(data, previous)))
    raise ValueError(f"unsupported codec {codec}")


def decode(codec: str, data: bytes, expected: int, previous: bytes | None = None) -> bytes:
    if codec == "raw":
        if len(data) != expected:
            raise ValueError("raw length mismatch")
        return bytes(data)
    if codec == "rle8":
        return rle_decode(data, expected)
    if codec == "rle16":
        return rle_decode(data, expected, 2)
    if codec == "packbits":
        return packbits_decode(data, expected)
    if codec == "lz4_block":
        return lz4_decode(data, expected)
    if codec == "xor_packbits":
        if previous is None or len(previous) != expected:
            raise ValueError("exact previous frame required")
        return bytes(a ^ b for a, b in zip(packbits_decode(data, expected), previous))
    raise ValueError(f"unsupported codec {codec}")


def exact_index8(wire565: bytes) -> tuple[bytes, bytes] | None:
    if len(wire565) % 2:
        raise ValueError("odd RGB565 byte count")
    palette: dict[bytes, int] = {}
    indices = bytearray()
    for pos in range(0, len(wire565), 2):
        color = wire565[pos:pos + 2]
        if color not in palette:
            if len(palette) == 256:
                return None
            palette[color] = len(palette)
        indices.append(palette[color])
    colors = b"".join(palette)
    return bytes(indices), colors + bytes(512 - len(colors))


def expand_index8(indices: bytes, palette: bytes) -> bytes:
    if len(palette) != 512:
        raise ValueError("INDEX8 palette must be 256 RGB565_BE entries")
    return b"".join(palette[x * 2:x * 2 + 2] for x in indices)


def rgb332(wire565: bytes) -> tuple[bytes, bytes]:
    encoded = bytearray()
    restored = bytearray()
    for (v,) in struct.iter_unpack(">H", wire565):
        r, g, b = v >> 11, (v >> 5) & 63, v & 31
        x = ((r >> 2) << 5) | ((g >> 3) << 2) | (b >> 3)
        encoded.append(x)
        out = ((((x >> 5) * 31 + 3) // 7) << 11) | (((((x >> 2) & 7) * 63 + 3) // 7) << 5) | (((x & 3) * 31 + 1) // 3)
        restored.extend(struct.pack(">H", out))
    return bytes(encoded), bytes(restored)


def rgb121_index4(wire565: bytes, width: int, ordered_dither: bool = False) -> tuple[bytes, bytes, bytes]:
    """Explicit coarse 16-colour RGB121 palette; never called exact INDEX8."""
    palette = bytearray()
    for i in range(16):
        v = ((i >> 3) * 31 << 11) | ((((i >> 1) & 3) * 21) << 5) | ((i & 1) * 31)
        palette.extend(struct.pack(">H", v))
    values = []
    bayer = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
    for pos, (v,) in enumerate(struct.iter_unpack(">H", wire565)):
        r, g, b = v >> 11, (v >> 5) & 63, v & 31
        if ordered_dither:
            offset = bayer[(pos // width) % 4][pos % 4] - 7.5
            r = min(31, max(0, r + offset * 31 / 16))
            g = min(63, max(0, g + offset * 21 / 16))
            b = min(31, max(0, b + offset * 31 / 16))
        values.append((int(r >= 16) << 3) | (min(3, int((g + 10) // 21)) << 1) | int(b >= 16))
    encoded = bytes((values[i] << 4) | (values[i + 1] if i + 1 < len(values) else 0) for i in range(0, len(values), 2))
    restored = b"".join(palette[x * 2:x * 2 + 2] for x in values)
    return encoded, bytes(palette), restored


def half_resolution(wire565: bytes, width: int, height: int) -> tuple[bytes, bytes]:
    if width % 2 or height % 2 or len(wire565) != width * height * 2:
        raise ValueError("even dimensions required")
    small = bytearray()
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            pos = (y * width + x) * 2
            small.extend(wire565[pos:pos + 2])
    out = bytearray()
    for y in range(height):
        for x in range(width):
            pos = ((y // 2) * (width // 2) + x // 2) * 2
            out.extend(small[pos:pos + 2])
    return bytes(small), bytes(out)


def visual_error(reference: bytes, candidate: bytes) -> dict:
    if len(reference) != len(candidate) or len(reference) % 2:
        raise ValueError("visual comparison extent mismatch")
    squares = absolute = maximum = changed = 0
    for (a,), (b,) in zip(struct.iter_unpack(">H", reference), struct.iter_unpack(">H", candidate)):
        changed += a != b
        channels_a = (((a >> 11) * 255 + 15) // 31, (((a >> 5) & 63) * 255 + 31) // 63, ((a & 31) * 255 + 15) // 31)
        channels_b = (((b >> 11) * 255 + 15) // 31, (((b >> 5) & 63) * 255 + 31) // 63, ((b & 31) * 255 + 15) // 31)
        for x, y in zip(channels_a, channels_b):
            err = abs(x - y)
            absolute += err
            squares += err * err
            maximum = max(maximum, err)
    pixels = len(reference) // 2
    return {"changed_pixels": changed, "pixels": pixels,
            "mean_absolute_rgb8": absolute / (pixels * 3) if pixels else 0,
            "mean_squared_rgb8": squares / (pixels * 3) if pixels else 0,
            "max_absolute_rgb8": maximum}


def identity(data: bytes) -> dict:
    return {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
            "crc32": f"{zlib.crc32(data):08x}"}
