"""Check physical manifest against firmware pin assignments; no electrical admission."""
import json,pathlib,re
p=pathlib.Path(__file__).resolve().parents[1]
f=json.loads((p/"fixture.json").read_text())
assert f["physical_admission"] is False and f["admitted_rates_hz"]==[] and f["status"]=="HOLD"
assert len(f["signals"])==8 and f["slot_bytes"]==1024 and f["slave_guard_bytes"]==4
for field,file in (("rp_gpio","pico/main.c"),("s3_gpio","esp32s3/main/main.c")):
    pin={k:int(v) for k,v in re.findall(r"PIN_([A-Z]+)=(\d+)",(p/file).read_text())}
    expect={s["signal"].replace("_n",""):s[field] for s in f["signals"]}
    assert pin==expect,(file,pin,expect)
    assert len(set(pin.values()))==len(pin)
    if field=="s3_gpio":
        assert not set(pin.values())&{0,3,19,20,26,27,28,29,30,31,32,33,34,35,36,37,45,46}
print("PASS exact candidate fixture pin assignments; no electrical admission")
