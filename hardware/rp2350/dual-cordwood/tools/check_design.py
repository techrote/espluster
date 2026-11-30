import csv,json,pathlib,sys
r=pathlib.Path(__file__).resolve().parents[1]
d=json.loads((r/"design.json").read_text())
assert d["schema"]==1 and d["default_population"]=="A-MEM" and len(d["tiles"])==2
assert d["board"]["layers"]==4 and d["board"]["min_track_mm"]>=.15 and d["board"]["min_space_mm"]>=.15
for name,p in d["population"].items():
    assert (p["STATIC18"]=="POP") != (p["PG18"]=="POP"),name
    assert (p["STATIC_LINK"]=="POP") != (p["PG_LINK"]=="POP"),name
    assert (p["STATIC18"]=="POP")== (p["STATIC_LINK"]=="POP"),name
    assert (p["PG18"]=="POP")== (p["PG_LINK"]=="POP"),name
assert d["population"]["A-MEM"]["PSRAM"]=="POP" and d["population"]["A-SAFE"]["PSRAM"]=="DNP"
bom=list(csv.DictReader((r/"bom-engineering.csv").open()))
for mpn in ("RP2350A","APS6404L-SQN-SN","AOTA-B201610S3R3-101-T"):
    assert any(x["MPN"]==mpn for x in bom),mpn
tp=list(csv.DictReader((r/"testpoints.csv").open()))
for tile in ("0","1"):
    signals={x["signal"] for x in tp if x["tile"]==tile}
    assert {"3V3","GND","1V1","1V8_QSPI","RUN","SWCLK","SWD","QMI_CS","QMI_CLK","QMI_DQ0","QMI_DQ1","QMI_DQ2","QMI_DQ3"}<=signals
print("PASS Rev-A electrical source contract, population interlock, principal BOM and per-tile test access")
