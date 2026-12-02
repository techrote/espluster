#!/usr/bin/env python3
"""Inspect actual SRAM-linked ELF sections; never report measured high-water."""
import argparse,json,pathlib,re,subprocess
def inspect(elf,tool="arm-none-eabi-objdump"):
    lines=subprocess.check_output([tool,"-h",str(elf)],text=True).splitlines()
    sections=[]
    for i,line in enumerate(lines):
        m=re.match(r"\s*\d+\s+(\S+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+",line)
        if not m or i+1==len(lines) or "ALLOC" not in lines[i+1]:continue
        name,size,address=m.group(1),int(m.group(2),16),int(m.group(3),16)
        if not size:continue
        if not 0x20000000<=address or address+size>0x20082000:
            raise SystemExit(f"Allocated section outside RP2350 SRAM: {name} {address:#x} {size}")
        sections.append({"name":name,"bytes":size,"address":hex(address)})
    if not sections:raise SystemExit("No allocated SRAM sections found")
    total=sum(s["bytes"] for s in sections)
    if total+16384>520*1024:raise SystemExit("Static footprint leaves less than16KiB unclaimed budget")
    return {"schema":1,"evidence":"actual-target-ELF-static-sections","physical":False,
            "elf":str(elf),"sections":sections,"static_allocated_bytes":total,
            "sram_total_bytes":520*1024,"additional_stack_budget_bytes":16384,
            "unclaimed_after_budget_bytes":520*1024-total-16384,
            "measured_stack_high_water":None,"measured_dma_throughput":None}
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("elf",type=pathlib.Path)
    p.add_argument("--output",type=pathlib.Path);a=p.parse_args();r=inspect(a.elf)
    text=json.dumps(r,indent=2)+"\n"
    if a.output:a.output.write_text(text)
    print(text)
