#!/usr/bin/env python3
"""Independent stdlib numerical/accounting oracle. No hardware performance.
Moving-sum FIR, scalar toroidal fields, direct double DFT and delay recurrence;
integer output/state CRCs exact; float workloads use explicit tolerances.
"""
from __future__ import annotations
import argparse
from array import array
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import zlib

def demand(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)

def pcm_bytes(values, signed: bool = True) -> bytes:
    data = array("h" if signed else "H", values)
    demand(data.itemsize == 2, "oracle requires 16-bit array elements")
    if sys.byteorder != "little":
        data.byteswap()
    return data.tobytes()

def crc(data: bytes) -> str:
    return f"{zlib.crc32(data):08x}"

def q15(value: int) -> int:
    result = (abs(value) + 16384) // 32768
    if value < 0:
        result = -result
    return max(-32768, min(32767, result))

def sat16(value: int) -> int:
    return max(-32768, min(32767, value))

def stimulus(n: int, salt: int) -> int:
    return ((n * 73 + salt) & 65535) - 32768

def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]

def fir_oracle(channels: int) -> bytes:
    outputs = []
    for salt in (17, 1701)[:channels]:
        source = [stimulus(n, salt) for n in range(8192)]
        running, output = 0, []
        for n, value in enumerate(source):
            running += value
            if n >= 32:
                running -= source[n - 32]
            output.append(q15(running * 1024))
        outputs.append(output)
    return b"".join(pcm_bytes(outputs[c][b * 256:(b + 1) * 256])
                    for b in range(32) for c in range(channels))

def delay_oracle() -> tuple[bytes, bytes]:
    ring, output = array("h", [0]) * 262144, array("h")
    for n in range(524544):
        old, value = ring[n % len(ring)], stimulus(n, 29)
        ring[n % len(ring)] = sat16(value + q15(old * 16384))
        output.append(q15(value * 8192 + old * 24576))
    return pcm_bytes(output), pcm_bytes(ring)

def ca_oracle() -> tuple[bytes, bytes]:
    w, h, seed = 64, 64, 0x2468ACE1
    world = bytearray()
    for _ in range(w * h):
        seed = (seed * 1664525 + 1013904223) & 0xFFFFFFFF
        world.append(int((seed >> 28) < 6))
    snapshots = bytearray()
    for tick in range(128):
        after = bytearray(w * h)
        for y in range(h):
            above, row, below = ((y - 1) % h) * w, y * w, ((y + 1) % h) * w
            for x in range(w):
                left, right = (x - 1) % w, (x + 1) % w
                neighbors = (world[above + left] + world[above + x] + world[above + right]
                             + world[row + left] + world[row + right]
                             + world[below + left] + world[below + x] + world[below + right])
                after[row + x] = neighbors == 3 or (neighbors == 2 and world[row + x])
        world = after
        if (tick + 1) % 16 == 0:
            snapshots.extend(world)
    return bytes(snapshots), bytes(world)

def diffusion_oracle() -> tuple[bytes, bytes]:
    w, h = 128, 128
    world = [(x * 193 + y * 977 + x * y * 7) & 65535 for y in range(h) for x in range(w)]
    snapshots = bytearray()
    for tick in range(64):
        after = [0] * (w * h)
        for y in range(h):
            above, row, below = ((y - 1) % h) * w, y * w, ((y + 1) % h) * w
            for x in range(w):
                c = world[row + x]
                delta = (world[above + x] + world[below + x] + world[row + (x - 1) % w]
                         + world[row + (x + 1) % w] - 4 * c)
                after[row + x] = c + (delta // 8 if delta >= 0 else -((-delta) // 8))
        world = after
        if (tick + 1) % 32 == 0:
            snapshots.extend(pcm_bytes(world, False))
    return bytes(snapshots), pcm_bytes(world, False)

def graphics_oracle() -> tuple[bytes, bytes]:
    palette = [((i & 31) << 11) | (((i * 3) & 63) << 5) | ((i * 7) & 31) for i in range(256)]
    background, snapshots = [i * 13 for i in range(1024)], bytearray()
    def triangle(value: int) -> int:
        value %= 256
        return 2 * value if value < 128 else 510 - 2 * value
    for frame in range(8):
        for i in range(1024):
            x, y, phase = i % 32 + 7, i // 32 + 13, frame * 11
            index = (triangle(x * 3 + phase) + triangle(y * 5 - phase)
                     + triangle(x + y + phase * 2)) // 3
            foreground, old, a = palette[index], background[i], i & 255
            out = 0
            for shift, mask in ((0, 31), (5, 63), (11, 31)):
                component = (((foreground >> shift) & mask) * a
                             + ((old >> shift) & mask) * (255 - a) + 127) // 255
                out |= component << shift
            background[i] = out
        snapshots.extend(pcm_bytes(background, False))
    return bytes(snapshots), pcm_bytes(background, False)

def oscillator_oracle() -> bytes:
    sine = [round(32767 * math.sin(2 * math.pi * i / 256)) for i in range(256)]
    phases, increments = [v * 12345 for v in range(8)], [(v + 1) << 24 for v in range(8)]
    output = []
    for _ in range(8192):
        total = 0
        for v in range(8):
            index, fraction = phases[v] >> 24, (phases[v] >> 8) & 65535
            difference = (sine[(index + 1) % 256] - sine[index]) * fraction
            interpolation = (abs(difference) + 32768) // 65536
            if difference < 0:
                interpolation = -interpolation
            total += (sine[index] + interpolation) * 1000
            phases[v] = (phases[v] + increments[v]) & 0xFFFFFFFF
        output.append(q15(total))
    demand(phases == [v * 12345 for v in range(8)], "oscillator wrap")
    return pcm_bytes(output)

SINE16 = [0, 7654, 14142, 18478, 20000, 18478, 14142, 7654,
          0, -7654, -14142, -18478, -20000, -18478, -14142, -7654]

def sdr_oracle() -> tuple[bytes, int, float]:
    spool = array("h")
    for n in range(262144):
        spool.append(SINE16[((n >> 3) + 4) & 15])
        spool.append(SINE16[(n >> 3) & 15])
    # Period128 divides a1024-input block. First FFT window has startup;
    # the remaining255 windows per pass share the steady-state reference.
    decimated, real_sum, imag_sum = [], 0, 0
    for n in range(2048):
        real_sum += spool[n * 2]
        imag_sum += spool[n * 2 + 1]
        if n >= 32:
            real_sum -= spool[(n - 32) * 2]
            imag_sum -= spool[(n - 32) * 2 + 1]
        if n % 4 == 3:
            decimated.append(complex(q15(real_sum * 1024) / 32768, q15(imag_sum * 1024) / 32768))
    def direct_power(window):
        power = []
        for k in range(256):
            value = 0j
            for n, sample in enumerate(window):
                angle = -2 * math.pi * n * k / 256
                value += sample * complex(math.cos(angle), math.sin(angle))
            power.append(abs(value) ** 2 / (256 ** 2))
        return power
    transient, steady = direct_power(decimated[:256]), direct_power(decimated[256:])
    mean = [(a + 255 * b) / 256 for a, b in zip(transient, steady)]
    peak = max(range(256), key=mean.__getitem__)
    return pcm_bytes(spool), peak, mean[peak]

def biquad_energy() -> float:
    coefficients = [[f32(v) for v in c] for c in (
        (.25, 0, 0, -.75, 0), (.2, .1, .05, -.7, .2),
        (.5, 0, 0, -.5, 0), (.15, .1, .05, -.8, .1))]
    state, energy = [[0.0, 0.0] for _ in coefficients], 0.0
    for n in range(8192):
        value = stimulus(n, 71) / 32768
        for j, (b0, b1, b2, a1, a2) in enumerate(coefficients):
            y = b0 * value + state[j][0]
            state[j] = [b1 * value - a1 * y + state[j][1], b2 * value - a2 * y]
            value = y
        energy += value * value
    return energy

def modal_energy() -> float:
    coefficients = []
    for mode in range(8):
        frequency = f32(f32(220) * f32(1 + f32(f32(mode) * f32(.17))))
        decay = f32(f32(.1) + f32(f32(mode) * f32(.02)))
        radius = f32(math.exp(f32(-1 / f32(decay * 48000))))
        angle = f32(f32(f32(6.2831853071795864769) * frequency) / 48000)
        a1, a2 = f32(f32(-2 * radius) * f32(math.cos(angle))), f32(radius * radius)
        coefficients.append((a1, a2, f32(.0005)))
    state, energy = [[0.0, 0.0] for _ in coefficients], 0.0
    for n in range(8192):
        excitation, total = float(n % 512 == 0), 0.0
        for j, (a1, a2, gain) in enumerate(coefficients):
            y = gain * excitation - a1 * state[j][0] - a2 * state[j][1]
            state[j] = [y, state[j][0]]
            total += y
        energy += total * total
    return energy

def validate(report: dict) -> dict:
    demand(report.get("schema") == "espl.compute.foundry.v1", "schema")
    demand(report.get("hardware_measured") is False, "physical evidence boundary")
    demand(report.get("physical_seconds") is None and report.get("target_cycles") is None, "timing boundary")
    workloads = {w["name"]: w for w in report["workloads"]}
    names = {"fir32_stream", "fir32_stereo_independent", "biquad_bank4", "delay_resident_512k",
             "ca_resident_64x64", "diffusion_resident_128x128", "field_palette_composite",
             "sdr_spool_decimate_spectrum", "oscillator_bank8", "modal_bank8"}
    demand(set(workloads) == names and len(report["workloads"]) == len(names), "complete unique catalogue")
    for name, w in workloads.items():
        demand(w["host_checks_passed"] is True, f"{name}: host checks")
        for key in ("jobs", "kernel_calls", "resident_bytes", "sram_state_bytes", "sram_scratch_bytes",
                    "logical_s3_input_bytes", "logical_s3_output_bytes", "logical_peer_payload_bytes", "macs", "scalar_ops"):
            demand(type(w[key]) is int and w[key] >= 0, f"{name}: invalid {key}")
    exact = 0
    def exact_output(name: str, output: bytes, state: bytes | None = None) -> None:
        nonlocal exact
        w = workloads[name]
        demand(w["numeric"] == "integer_exact", f"{name}: integer contract")
        demand(w["result_crc32_le"] == crc(output), f"{name}: output CRC")
        demand(w["logical_s3_output_bytes"] == len(output), f"{name}: return byte count")
        if state is not None:
            demand(w["state_crc32_le"] == crc(state), f"{name}: state CRC")
        exact += 1
    exact_output("fir32_stream", fir_oracle(1))
    exact_output("fir32_stereo_independent", fir_oracle(2))
    exact_output("delay_resident_512k", *delay_oracle())
    exact_output("ca_resident_64x64", *ca_oracle())
    exact_output("diffusion_resident_128x128", *diffusion_oracle())
    exact_output("field_palette_composite", *graphics_oracle())
    exact_output("oscillator_bank8", oscillator_oracle())
    expected = {
        "fir32_stream": (32, 32, 0, 16448, 16384, 0, 262144, 32768),
        "fir32_stereo_independent": (64, 64, 0, 32896, 32768, 0, 524288, 65536),
        "biquad_bank4": (32, 32, 0, 16464, 16384, 0, 131072, 32768),
        "delay_resident_512k": (2049, 2049, 524288, 1049088, 1049088, 0, 1573632, 2098176),
        "ca_resident_64x64": (8, 256, 8192, 4096, 32768, 32768, 0, 6815744),
        "diffusion_resident_128x128": (2, 128, 65536, 32768, 65536, 65536, 0, 8388608),
        "field_palette_composite": (8, 24, 2560, 2656, 16384, 0, 24576, 335872),
        "sdr_spool_decimate_spectrum": (4, 3072, 1048576, 1048640, 4096, 1048576, 17301504, 21233664),
        "oscillator_bank8": (32, 32, 0, 96, 16384, 0, 65536, 540672),
        "modal_bank8": (32, 32, 0, 160, 16384, 0, 196608, 0),
    }
    columns = ("jobs", "kernel_calls", "resident_bytes", "logical_s3_input_bytes",
               "logical_s3_output_bytes", "logical_peer_payload_bytes", "macs", "scalar_ops")
    for name, values in expected.items():
        for key, value in zip(columns, values):
            demand(workloads[name][key] == value, f"{name}: accounting {key}")
    spool, peak, power = sdr_oracle()
    sdr = workloads["sdr_spool_decimate_spectrum"]
    demand(sdr["state_crc32_le"] == crc(spool), "SDR spool CRC")
    demand(sdr["details"]["peak_bin"] == peak == 8, "SDR direct DFT peak")
    demand(abs(sdr["details"]["mean_peak_power"] - power) < 0.00001, "SDR direct DFT power")
    b_energy, m_energy = biquad_energy(), modal_energy()
    demand(abs(workloads["biquad_bank4"]["details"]["host_output_energy"] - b_energy) < 0.002,
           "biquad double reference energy")
    demand(abs(workloads["modal_bank8"]["details"]["host_output_energy"] - m_energy) < 0.02,
           "modal double reference energy")
    return {"schema": "espl.compute.foundry.oracle.v1", "passed": True,
            "integer_output_crcs_verified": exact, "float_workloads_verified": 3,
            "workload_accounts_verified": len(names), "hardware_measured": False,
            "sdr_direct_dft_peak_bin": peak, "sdr_direct_dft_mean_power": power,
            "biquad_double_energy": b_energy, "modal_double_energy": m_energy}

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", nargs="?", type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--write-oracle", type=Path)
    args = parser.parse_args()
    if (args.executable is None) == (args.report is None):
        parser.error("provide exactly one executable or --report")
    if args.report is not None:
        report = json.loads(args.report.read_text(encoding="utf-8"))
    else:
        run = subprocess.run([str(args.executable.resolve())], capture_output=True, text=True,
                             check=True, timeout=120)
        report = json.loads(run.stdout)
    verdict = validate(report)
    if args.write_oracle:
        args.write_oracle.parent.mkdir(parents=True, exist_ok=True)
        args.write_oracle.write_text(json.dumps(verdict, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(verdict, sort_keys=True))

if __name__ == "__main__":
    main()
