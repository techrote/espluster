import csv,hashlib,json,pathlib,re,sys
ROOT=pathlib.Path(__file__).resolve().parents[1]
def die(msg):raise SystemExit("FAIL: "+msg)
rows=list(csv.DictReader((ROOT/"population-matrix.csv").open()))
if {r["variant"] for r in rows}!={"A-SAFE","A-MEM","A-PG"}:die("population variants")
for r in rows:
    if r["variant"] == "A-PG":
        if r["implemented"] != "no": die("A-PG is not implemented")
        if any(r[k] != "UNIMPLEMENTED" for k in ("RP0","PSRAM0","STATIC18_0","SWITCH18_0","RP1","PSRAM1","STATIC18_1","SWITCH18_1")):
            die("A-PG must not masquerade as a buildable population")
        continue
    if r["implemented"] != "yes": die("static source variant missing")
    for bank in ("0","1"):
        if r["RP"+bank] != "POP" or r["STATIC18_"+bank] != "POP" or r["SWITCH18_"+bank] != "ABSENT":
            die(f'{r["variant"]} bank{bank}: static 1V8 source only')
        if r["PSRAM"+bank] != ("POP" if r["variant"] == "A-MEM" else "DNP"):
            die("PSRAM population mismatch")
m=json.loads((ROOT/"mechanical.json").read_text())
if m["status"]!="FIRST_ARTICLE_ELECTRICAL_UNBLOCKED__DIRECT_CORDWOOD_HOLD" or m["s3_supermini"]["plan_view_accepted"] is not True:die("mechanical datum state")
if m["s3_supermini"]["width_mm"]!=23.50 or m["s3_supermini"]["length_mm"]!=18.00 or m["s3_supermini"]["pin_row_outer_datum_spacing_mm"]!=20.32:die("owner XY datum changed")
if any(m["s3_supermini"][k] is not None for k in ("thickness_mm","usb_overhang_mm","max_component_height_mm","cordwood_stack_pitch_mm")):die("unmeasured Z datum silently filled")
parts=list(csv.DictReader((ROOT/"components.csv").open()))
for p in parts:
    if not p["mpn"] or not p["package"]:die("incomplete component identity")
if not any(p["mpn"]=="RP2350A" and p["lcsc"]=="C42411118" for p in parts):die("RP identity")
if not any(p["mpn"]=="APS6404L-SQN-SN" and p["lcsc"]=="C5360304" for p in parts):die("PSRAM identity")
assert m["first_article"]["direct_cordwood_mating"] is False and m["first_article"]["mechanical_release_blocked"] is False
print("PASS implemented static populations, principal identities and inherited owner XY datum; source only, no PCB/electrical qualification")
