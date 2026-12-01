import json,pathlib,re
root=pathlib.Path(__file__).resolve().parents[1]
f=json.loads((root/"fixture.json").read_text())
assert f["physical_admission"] is False and f["admitted_rates_hz"]==[]
for field,name in (("rp_gpio","pico/main.c"),("s3_gpio","esp32s3/main/main.c")):
    pins={k:int(v) for k,v in re.findall(r"PIN_([A-Z]+)=(\d+)",(root/name).read_text())}
    assert pins=={x["signal"].replace("_n",""):x[field] for x in f["signals"]},(name,pins)
assert len(f["signals"])==8
print("PASS 003 candidate wiring matches both firmware sources; physical HOLD")
