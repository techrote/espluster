#!/usr/bin/env python3
"""Finite actual host C/encoded-worker crossover experiment, never MCU prediction.

Local kernel and local kernel+bitwise-CRC timings come from a compiled C helper.
Remote timings use the existing encoded native worker and independently checked
Python client. Resident inputs remain resident; mutable output is published only
after the repeated experiment. No physical transport is opened.
"""
from __future__ import annotations
import argparse
import csv
import hashlib
import json
import pathlib
import platform
import statistics
import subprocess
import time
import zlib

from fabric_client import Client, ProcessLink, ProtocolError

ROOT = pathlib.Path(__file__).resolve().parents[3]
KERNELS = {"palette": 14, "copy": 1, "xor": 16}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def counters(client):
    return dict(roundtrips=client.calls, wire_tx_bytes=client.wire_tx_bytes,
                wire_rx_bytes=client.wire_rx_bytes, retries=client.retries)


def difference(client, before):
    return {key: value-before[key] for key, value in counters(client).items()}


def fixture(operation, pixels):
    a = bytes((i*79+11) & 255 for i in range(pixels*2))
    b = bytes((i*23+7) & 255 for i in range(pixels*2))
    indices = bytes((i*11+i//251+19) & 255 for i in range(pixels))
    palette = bytes((i*37+i//17) & 255 for i in range(512))
    if operation == "palette":
        return indices, palette, b"".join(palette[2*i:2*i+2] for i in indices)
    if operation == "copy":
        return a, None, a
    return a, b, bytes(x ^ y for x, y in zip(a, b))


def allocate(client, source, auxiliary, expected):
    src = client.alloc(len(source)); client.write(src, source)
    client.publish(src, len(source), zlib.crc32(source))
    aux = (0, 0)
    if auxiliary is not None:
        aux = client.alloc(len(auxiliary)); client.write(aux, auxiliary)
        client.publish(aux, len(auxiliary), zlib.crc32(auxiliary))
    dst = client.alloc(len(expected))
    return src, aux, dst


def execute(client, operation, pixels, handles, expected_crc):
    src, aux, dst = handles
    result = client.finish(client.submit(KERNELS[operation], source=src, auxiliary=aux,
                                         destination=dst, count=pixels if operation == "palette" else pixels*2))
    remote_read, remote_write = result["read_bytes"], result["write_bytes"]
    jobs = 1
    # Legacy CM_COPY reports status, not an output CRC. Obtain the same
    # integrity result with existing CM_CRC; never compare less work silently.
    if operation == "copy":
        result = client.finish(client.submit(2, source=dst, count=pixels*2))
        remote_read += result["read_bytes"]; remote_write += result["write_bytes"]; jobs += 1
    if result["result"] != expected_crc:
        raise ProtocolError("resident output checksum mismatch")
    return dict(remote_read_bytes=remote_read, remote_write_bytes=remote_write, service_jobs=jobs)


def free_handles(client, handles):
    for handle in handles:
        if handle != (0, 0):
            client.free(handle)


def sample_remote(client, operation, pixels, mode, source, auxiliary, expected, resident):
    expected_crc = zlib.crc32(expected)
    before = counters(client); start = time.perf_counter_ns()
    if mode == "fresh_transfer":
        handles = allocate(client, source, auxiliary, expected)
        work = execute(client, operation, pixels, handles, expected_crc)
        client.publish(handles[2], len(expected), expected_crc)
        actual = client.read(handles[2], len(expected))
        free_handles(client, handles)
        input_bytes, output_bytes = len(source)+(len(auxiliary) if auxiliary is not None else 0), len(expected)
    else:
        work = execute(client, operation, pixels, resident, expected_crc)
        actual = client.read(resident[2], len(expected)) if mode == "resident_readback" else None
        input_bytes, output_bytes = 0, len(expected) if actual is not None else 0
    elapsed = time.perf_counter_ns()-start
    if actual is not None and actual != expected:
        raise ProtocolError("offload readback differs from exact independent reference")
    return dict(mode=mode, elapsed_ns=elapsed, ns_per_call=elapsed, iterations=1,
                input_payload_bytes=input_bytes, output_payload_bytes=output_bytes,
                crc32=f"{expected_crc:08x}", exact=True, verification_timed=False,
                **difference(client, before), **work)


def sample_local(executable, operation, pixels, mode, timeout):
    iterations = max(8, min(20000, (3000000+pixels-1)//pixels))
    command = [str(executable), operation, str(pixels), str(iterations), "8", mode]
    start = time.perf_counter_ns()
    run = subprocess.run(command, capture_output=True, text=True, timeout=timeout, check=True)
    wall = time.perf_counter_ns()-start
    result = json.loads(run.stdout)
    if not result["exact"] or result["pixels"] != pixels or result["mode"] != mode:
        raise ValueError("local C benchmark identity mismatch")
    result.update(local_process_wall_ns=wall, input_payload_bytes=0, output_payload_bytes=0,
                  roundtrips=0, wire_tx_bytes=0, wire_rx_bytes=0, retries=0,
                  remote_read_bytes=0, remote_write_bytes=0, service_jobs=0)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=pathlib.Path, required=True)
    parser.add_argument("--local", type=pathlib.Path, required=True)
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--sizes", type=int, nargs="+", default=[7, 239, 320, 4097, 76800])
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--timeout", type=float, default=30)
    parser.add_argument("--build-receipt", type=pathlib.Path)
    args = parser.parse_args()
    if not 1 <= args.runs <= 10 or not 1 <= args.timeout <= 60 or not args.sizes or len(args.sizes) > 12 or any(not 1 <= n <= 76800 for n in args.sizes):
        parser.error("finite run/size/timeout limits required")
    args.worker = args.worker.resolve(); args.local = args.local.resolve(); args.out.mkdir(parents=True, exist_ok=True)
    receipt = dict(schema="espluster.graphics.crossover.v1", measurement_class="host-benchmark", physical_measurements=False,
                   platform=platform.platform(), python=platform.python_version(),
                   worker_sha256=sha(args.worker), local_sha256=sha(args.local),
                   source_inputs={str(path.relative_to(ROOT)): sha(path) for path in [pathlib.Path(__file__),
                       pathlib.Path(__file__).with_name("fabric_client.py"), ROOT/"runtime/graphics/kernels/benchmark.c", ROOT/"runtime/graphics/kernels/src/gfx_kernels.c"]},
                   method={"repeats": args.runs, "local_warmup_calls": 8, "remote_warmup_per_mode": 1,
                           "alternating_mode_order": True, "process_startup_separate": True,
                           "crc_control": "bitwise reference CRC32 matches service algorithm; optimized local kernel-only also reported",
                           "fresh_scope": "allocate, upload, input publish, operation+CRC, output publish, exact readback, free",
                           "resident_scope": "existing immutable inputs, mutable reused destination, command/poll/release and output checksum; readback separate",
                           "verification": "exact bytes checked outside timed interval; checksum status validated during command completion",
                           "warm_cache": True, "target_extrapolation": False},
                   setups=[], warmups=[], samples=[], aggregates=[])
    if args.build_receipt:
        built = json.loads(args.build_receipt.read_text())
        if built["files"][args.worker.name] != receipt["worker_sha256"] or built["files"][args.local.name] != receipt["local_sha256"]:
            raise ValueError("benchmark executables differ from the supplied build receipt")
        receipt["build_receipt"] = built
    modes = ["kernel", "kernel_crc", "fresh_transfer", "resident_checksum", "resident_readback"]
    for operation in KERNELS:
        for pixels in args.sizes:
            source, auxiliary, expected = fixture(operation, pixels)
            expected_crc = f"{zlib.crc32(expected):08x}"
            started = time.perf_counter_ns(); link = ProcessLink(args.worker)
            client = Client(link, timeout=min(args.timeout, 10))
            try:
                client.hello(); client.negotiate()
                startup = time.perf_counter_ns()-started
                before = counters(client); started = time.perf_counter_ns()
                resident = allocate(client, source, auxiliary, expected)
            except BaseException:
                client.close()
                raise
            setup = dict(operation=operation, pixels=pixels, startup_handshake_ns=startup,
                         resident_setup_ns=time.perf_counter_ns()-started, **difference(client, before),
                         source_sha256=hashlib.sha256(source).hexdigest(), reference_sha256=hashlib.sha256(expected).hexdigest())
            receipt["setups"].append(setup)
            try:
                for mode in modes[2:]:
                    warm = sample_remote(client, operation, pixels, mode, source, auxiliary, expected, resident)
                    warm.update(operation=operation, pixels=pixels, warmup=True); receipt["warmups"].append(warm)
                for repeat in range(args.runs):
                    order = modes if repeat % 2 == 0 else list(reversed(modes))
                    for position, mode in enumerate(order):
                        row = sample_local(args.local, operation, pixels, mode, args.timeout) if mode in modes[:2] else sample_remote(
                            client, operation, pixels, mode, source, auxiliary, expected, resident)
                        if row["crc32"] != expected_crc:
                            raise AssertionError("local/remote fixture identities disagree")
                        row.update(operation=operation, pixels=pixels, repeat=repeat, order=position)
                        receipt["samples"].append(row)
                    (args.out/"results.json").write_text(json.dumps(receipt, indent=2)+"\n")
                # Publish only after repeated writes. Record that cost separately.
                before = counters(client); started = time.perf_counter_ns()
                client.publish(resident[2], len(expected), zlib.crc32(expected))
                if client.read(resident[2], len(expected)) != expected:
                    raise AssertionError("final resident publication changed bytes")
                free_handles(client, resident)
                setup["final_publish_readback_free_ns"] = time.perf_counter_ns()-started
                setup["final_publish_counters"] = difference(client, before)
            finally:
                client.close()
                setup["worker_diagnostics"] = link.diagnostics
            print(json.dumps(dict(operation=operation, pixels=pixels, status="PASS", samples=args.runs*len(modes))), flush=True)
    for operation in KERNELS:
        for pixels in args.sizes:
            for mode in modes:
                rows = [row for row in receipt["samples"] if row["operation"] == operation and row["pixels"] == pixels and row["mode"] == mode]
                values = sorted(row["ns_per_call"] for row in rows)
                receipt["aggregates"].append(dict(operation=operation, pixels=pixels, mode=mode, runs=len(values),
                    median_ns=statistics.median(values), minimum_ns=min(values), maximum_ns=max(values),
                    median_roundtrips=statistics.median(row["roundtrips"] for row in rows),
                    median_wire_bytes=statistics.median(row["wire_tx_bytes"]+row["wire_rx_bytes"] for row in rows)))
    (args.out/"results.json").write_text(json.dumps(receipt, indent=2)+"\n")
    columns = ["operation", "pixels", "repeat", "order", "mode", "ns_per_call", "elapsed_ns", "iterations",
               "input_payload_bytes", "output_payload_bytes", "roundtrips", "wire_tx_bytes", "wire_rx_bytes", "retries",
               "remote_read_bytes", "remote_write_bytes", "service_jobs", "crc32", "exact"]
    with (args.out/"raw-samples.csv").open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=columns, extrasaction="ignore")
        writer.writeheader(); writer.writerows(receipt["samples"])
    print(json.dumps(dict(status="PASS", samples=len(receipt["samples"]), physical=False, output=str(args.out))))


if __name__ == "__main__":
    main()
