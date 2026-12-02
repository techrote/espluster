import json,pathlib
root=pathlib.Path(__file__).resolve().parents[1];p=json.loads((root/"profiles.json").read_text())
assert p["schema"]==1 and p["physical_admission"] is False
assert p["slot_bytes"]==1024 and p["max_block"]==960
expected={"aux-hat":(2,1),"aux-devbase":(2,1),"dual-cordwood":(2,0),"quad-cordwood":(4,0)}
assert len(p["profiles"])==4
for x in p["profiles"]:
    assert (x["memory_tiles"],x["aux"])==expected.pop(x["id"])
    assert x["psram_nominal_mib"]==8*x["memory_tiles"]
    assert x["model_clients"]<=8 and x["hardware_status"]=="HOLD" and x["bank_gpio"]==[]
assert not expected
print("PASS four unqualified logical board profiles")
