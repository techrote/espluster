import csv,json,pathlib
r=pathlib.Path(__file__).resolve().parents[1]
p=json.loads((r/"placement.json").read_text());s=json.loads((r/"stackup.json").read_text());j=json.loads((r/"jlc-capability-snapshot.json").read_text())
assert p["schema"]==s["schema"]==j["schema"]==1 and len(p["tiles"])==2
assert s["layers"][1]["function"]=="uninterrupted GND"
assert p["rules"]["general_track_mm"]>=j["rigid"]["min_multilayer_track_space_mm"][0]
assert p["rules"]["general_space_mm"]>=j["rigid"]["min_multilayer_track_space_mm"][1]
assert p["rules"]["edge_copper_mm"]>=j["rigid"]["routed_edge_copper_min_mm"]
assert p["rules"]["qmi_via_target"]==0
for t in p["tiles"]:
    rp=t["RP2350A"];ram=t["APS6404L"]
    dx=rp["x"]-ram["x"];dy=rp["y"]-ram["y"]
    assert (dx*dx+dy*dy)**.5<=p["rules"]["qmi_max_endpoint_separation_mm"]
routes=list(csv.DictReader((r/"route-budget.csv").open()))
assert sum(x["group"]=="QMI" for x in routes)==2
print("PASS 4-layer floorplan/routing budget against captured JLC regular capability; FINAL mechanical/order stack HOLD")
