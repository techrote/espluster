"""Independent Python validation of the actual compiled firmware report serializer.
The C actor runs in a host slot simulation. This is synthetic, not physical."""
import json,pathlib,subprocess,sys
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools"))
from check_logs import evaluate
raw=subprocess.check_output([sys.argv[1],"--reports"],text=True)
records=[json.loads(l.split("FABRIC_RESULT ",1)[1]) for l in raw.splitlines() if "FABRIC_RESULT " in l]
assert len(records)==8
meta={"evidence_kind":"synthetic","operator":"test","rp_revision":"synthetic","s3_revision":"synthetic",
      "fixture_revision":"synthetic","source_commit":"a"*40,"scope_trace_sha256":"b"*64,
      "rp_binary_sha256":"c"*64,"s3_binary_sha256":"d"*64}
for i in range(0,8,2):
    result=evaluate(records[i],records[i+1],meta)
    assert result["verdict"]=="REPORTS_MATCH_NOT_PHYSICAL_ADMISSION",result
    assert result["physical_admission"] is False
print("PASS four actual C report pairs verified by independent Python checker; synthetic only")
