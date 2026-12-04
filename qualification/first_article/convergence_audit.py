"""Independent source-matched native PCB seed graph and assembly intent audit.
Never generates JLC ordering BOM/CPL or admits a physical population.
"""
import argparse, csv, json, sys
from pathlib import Path
import xml.etree.ElementTree as ET
from preflight import board_graph, compare_graph, ledger, source_identity, digest, require, write_json, inventory

def classify(ref, row, population):
    require(population in ("A-SAFE","A-MEM"),"unimplemented population")
    if population not in row["Population"].split():
        return "DNP"
    if ref.startswith("J"):
        return "MANUAL_THT_CANDIDATE"
    return "SMT_CANDIDATE_NOT_ORDERABLE"

def audit(repo, xml, pcb, out):
    import pcbnew
    hw=repo/"hardware/rp2350/dual-cordwood"
    identity=source_identity(repo)
    require(out.is_dir(),"missing evidence directory")
    board=pcbnew.LoadBoard(str(pcb))
    a,b=board_graph(pcb)
    comps={c.attrib["ref"]:c for c in ET.parse(xml).getroot().findall("./components/comp")}
    vals={f.GetReference():f.GetValue() for f in board.GetFootprints() if f.GetReference() in comps}
    require(vals=={r:c.findtext("value") for r,c in comps.items()},"PCB/schematic value disagreement")
    report={"source":identity,"board_sha256":digest(pcb),"netlist_sha256":digest(xml),
            "disposition":"DRAFT_HOLD","fabrication_authorized":False,"physical_qualification":"NOT_RUN","populations":{}}
    for pop in ("A-SAFE","A-MEM"):
        expected,fitted=ledger(hw,pop)
        compare_graph(xml,a,b,expected)
        require(len(expected)==123,"unexpected electrical reference count")
        counts={};missing=[]
        with (out/(pop+"-assembly-intent.csv")).open("w",newline="",encoding="utf-8") as fp:
            w=csv.writer(fp);w.writerow(["Reference","Value","Footprint","CandidateMPN","CandidateLCSC","Disposition","Orderable"])
            for ref,row in sorted(expected.items()):
                kind=classify(ref,row,pop);counts[kind]=counts.get(kind,0)+1
                if kind.startswith("SMT") and (not row["MPN"] or not row["LCSC"]): missing.append(ref)
                w.writerow([ref,vals[ref],a[ref],row["MPN"],row["LCSC"],kind,"NO"])
        require(counts.get("DNP")== (3 if pop=="A-SAFE" else 1),"population count disagreement")
        require(counts.get("MANUAL_THT_CANDIDATE")==7,"unexpected header population")
        report["populations"][pop]={"electrical_references":len(expected),"fitted":len(fitted),"dispositions":counts,
                                    "missing_smt_mpn_or_lcsc":missing,"assembly_stock_verified":False}
    report["mechanical_refs"]=sorted(set(f.GetReference() for f in board.GetFootprints())-set(comps))
    report["pin_graph"]="PASS";report["native_drc"]="SEPARATE_REQUIRED"
    write_json(out/"convergence-audit.json",report)
    print(json.dumps(report["populations"],indent=2))

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    for x in ("repo","xml","pcb","out"): p.add_argument("--"+x,type=Path,required=True)
    a=p.parse_args();audit(a.repo.resolve(),a.xml.resolve(),a.pcb.resolve(),a.out.resolve())
