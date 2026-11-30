import csv,hashlib,json,pathlib,re,sys
ROOT=pathlib.Path(__file__).resolve().parents[1]
def die(msg):raise SystemExit("FAIL: "+msg)
rows=list(csv.DictReader((ROOT/"population-matrix.csv").open()))
if {r["variant"] for r in rows}!={"A-SAFE","A-MEM","A-PG"}:die("population variants")
for r in rows:
    for bank in ("0","1"):
        static=r["STATIC18_"+bank]=="POP"; switched=r["SWITCH18_"+bank]=="POP"
        if static==switched:die(f'{r["variant"]} bank{bank}: exactly one 1V8 source path required')
        if r["PSRAM"+bank]=="POP" and not (static or switched):die("PSRAM without rail")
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
print("PASS population exclusivity, principal identities, owner XY datum; Rev-A electrical first article independent of direct-cordwood Z datum")
