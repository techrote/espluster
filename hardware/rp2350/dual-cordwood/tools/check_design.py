#!/usr/bin/env python3
"""Metadata consistency only; native netlist/ERC and physical tests are separate gates."""
import csv
import json
import pathlib

r = pathlib.Path(__file__).resolve().parents[1]
d = json.loads((r / "design.json").read_text())
assert d["schema"] == 1 and d["default_population"] == "A-SAFE" and len(d["tiles"]) == 2
assert d["board"]["layers"] == 4 and d["board"]["min_track_mm"] >= .15 and d["board"]["min_space_mm"] >= .15
assert set(d["population"]) == {"A-SAFE", "A-MEM", "A-PG"}
for name in ("A-SAFE", "A-MEM"):
    p = d["population"][name]
    assert p["implemented"] is True and p["STATIC18"] == "POP", name
    assert p["PG18"] == p["STATIC_LINK"] == p["PG_LINK"] == "ABSENT", name
assert d["population"]["A-MEM"]["PSRAM"] == "POP"
assert d["population"]["A-SAFE"]["PSRAM"] == "DNP"
assert d["population"]["A-PG"]["implemented"] is False
assert all(d["population"]["A-PG"][k] == "UNIMPLEMENTED"
           for k in ("PSRAM", "STATIC18", "PG18", "STATIC_LINK", "PG_LINK"))
for t in d["tiles"]:
    assert t["ldo_pg"] is None and t["rail_select"] == [] and t["test"] == []
assert [(t["mcu"], t["psram"], t["ldo_static"], t["swd"]) for t in d["tiles"]] == [
    ("U1", "U2", "U3", "J301"), ("U11", "U12", "U13", "J302")]
bom = list(csv.DictReader((r / "bom-engineering.csv").open()))
for mpn in ("RP2350A", "APS6404L-SQN-SN", "AOTA-B201610S3R3-101-T"):
    assert any(x["MPN"] == mpn for x in bom), mpn
refs = [ref for x in bom for ref in x["Designator"].split()]
assert len(refs) == len(set(refs))
assert {"U4", "U5", "U6", "U7", "U8", "U9", "U14", "U15", "U16", "U17", "U18", "U19", "J601", "J602"} <= set(refs)
assert all("A-PG" not in x["Population"] for x in bom)
tp = list(csv.DictReader((r / "testpoints.csv").open()))
for tile in ("0", "1"):
    rows = [x for x in tp if x["tile"] == tile]
    assert {x["signal"] for x in rows} >= {
        "3V3", "GND", "1V1", "1V8_QSPI", "RUN", "SWCLK", "SWD",
        "QMI_CS", "QMI_CLK", "QMI_DQ0", "QMI_DQ1", "QMI_DQ2", "QMI_DQ3"}
    assert all(x["source_node"] and "pending" in x["status"] for x in rows)
print("PASS ISO005B candidate metadata, actual tile/debug BOM refs and measurement requirements; no release qualification")
