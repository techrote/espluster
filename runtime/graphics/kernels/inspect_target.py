#!/usr/bin/env python3
"""Record actual linked Xtensa instructions; never infer target timings."""
import argparse
import hashlib
import json
import pathlib
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", type=pathlib.Path, required=True)
    parser.add_argument("--objdump", required=True)
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--require-pie", action="store_true")
    args = parser.parse_args()
    names = ["gxk_palette_expand", "gxk_byteswap16", "gxk_xor", "gxk_blend565", "gxk_crc32", "gxk_copy",
             "gxk_s3_xor_blocks", "gxk_s3_copy_blocks"]
    disassembly = {}
    for name in names:
        result = subprocess.run([args.objdump, "-d", "--disassemble=" + name, str(args.elf)],
                                text=True, capture_output=True, check=True)
        if "<" + name + ">:" in result.stdout:
            disassembly[name] = result.stdout
    vector_xor = disassembly.get("gxk_s3_xor_blocks", "")
    vector_copy = disassembly.get("gxk_s3_copy_blocks", "")
    pie = all(op in vector_xor for op in ("ee.vld.128.ip", "ee.xorq", "ee.vst.128.ip")) and all(
        op in vector_copy for op in ("ee.vld.128.ip", "ee.vst.128.ip"))
    called = "gxk_s3_xor_blocks" in disassembly.get("gxk_xor", "") and "gxk_s3_copy_blocks" in disassembly.get("gxk_copy", "")
    args.out.mkdir(parents=True, exist_ok=True)
    for name, content in disassembly.items():
        (args.out / (name + ".txt")).write_text(content)
    report = {"measurement_class": "compiled-target-resource-observation", "elf": str(args.elf.resolve()),
              "elf_sha256": hashlib.sha256(args.elf.read_bytes()).hexdigest(),
              "objdump": subprocess.run([args.objdump, "--version"], text=True, capture_output=True, check=True).stdout.splitlines()[0],
              "symbols_found": list(disassembly), "s3_pie_opcodes_present": pie,
              "public_wrappers_call_pie": called,
              "physically_executed": False, "speedup_demonstrated": False,
              "interpretation": "ISA presence and call reachability only; board correctness, preemption stability and speed remain unmeasured."}
    (args.out / "instructions.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))
    if args.require_pie and not (pie and called):
        raise SystemExit("required linked PIE instructions or wrapper calls missing")


if __name__ == "__main__":
    main()
