#!/usr/bin/env python3
"""Small-batch evidence gate. Catalogue visibility cannot satisfy live assembly allocation."""
import json, sys, datetime, pathlib, copy, math
ROOT=pathlib.Path(__file__).resolve().parent
def check(d, now):
    issues=[]
    def need(ok, key):
        if not ok: issues.append(key)
    boards=d.get("reference_boards")
    need(type(boards) is int and boards==2,"reference batch")
    rows=d["references"]; fitted={r["reference"]:r for r in rows if r["fitted_B_MEM"]}
    need(len(rows)==127 and len(fitted)==126 and len({r["reference"] for r in rows})==127,"reference/population count")
    seen=set()
    for g in d["groups"]:
        refs=g["references"]; key=g["key"]; rr=[fitted.get(r) for r in refs]
        need(bool(refs) and len(set(refs))==len(refs) and not seen.intersection(refs) and all(rr),key+":membership")
        seen.update(refs)
        need(g["quantity_per_board"]==len(refs) and g["required_2"]==2*len(refs) and g["required_5"]==5*len(refs),key+":quantity")
        if not rr or not all(rr): continue
        r=rr[0]
        need(bool(r.get("sku")) and all(x.get("sku")==r["sku"] and x.get("mpn")==r.get("mpn") and x.get("footprint")==r["footprint"] for x in rr),key+":identity")
        for x in rr:
            p=x["reference"]+":"
            need(bool(x.get("manufacturer") and x.get("mpn") and x.get("sku")),p+"MPN/SKU")
            need(bool(x.get("datasheet_url") and x.get("datasheet_revision") and x.get("package_verified")),p+"datasheet/package")
            need(bool(x.get("assembly_verified") and x.get("order_evidence")),p+"path/evidence")
            try: age=now-datetime.datetime.fromisoformat(x["observed_at"].replace("Z","+00:00"))
            except (AttributeError,TypeError,ValueError,KeyError): age=None
            need(age is not None and datetime.timedelta(0)<=age<=datetime.timedelta(days=1),p+"freshness")
            if x.get("assembly_path")=="manual":
                need(x["footprint"].startswith("Connector_PinHeader_") and bool(x.get("manual_purchase_source") and x.get("stock_verified")),p+"manual exception")
            else:
                need(bool(x.get("jlcpcb_url") and x.get("assembly_stock_verified") and x.get("assembly_class") in ("Basic","Extended") and x.get("catalogue_eligibility") and x.get("attrition_verified")),p+"assembly inventory")
        a=g.get("supplier_attrition_2"); m=g.get("minimum_placement_quantity"); moq=r.get("moq"); multiple=r.get("multiple")
        if not all(type(z) is int and z>=0 for z in (a,m,moq,multiple)) or not moq or not multiple:
            issues.append(key+":unknown supplier order quantities");continue
        q=math.ceil(max(g["required_2"]+a,m,moq)/multiple)*multiple
        need(g.get("effective_purchase_quantity")==q,key+":purchase quantity")
        need(all(type(x.get("stock") if x.get("assembly_path")=="manual" else x.get("assembly_stock")) is int and (x["stock"] if x.get("assembly_path")=="manual" else x["assembly_stock"])>=q for x in rr),key+":available inventory")
        breaks=[b for b in (r.get("price_breaks") or []) if type(b.get("quantity")) is int and 0<b["quantity"]<=q and isinstance(b.get("unit_usd"),(float,int)) and b["unit_usd"]>0]
        need(bool(breaks) and isinstance(g.get("effective_cost_usd"),(float,int)) and abs(g["effective_cost_usd"]-q*max(breaks,key=lambda b:b["quantity"])["unit_usd"])<0.01,key+":cost")
    need(seen==set(fitted),"all fitted references assigned")
    return issues

def selftest(d,now):
    # Fully populated synthetic evidence, never supplier evidence.
    v=copy.deepcopy(d); rows={r["reference"]:r for r in v["references"]}
    for i,g in enumerate(v["groups"]):
        q=g["required_2"]
        g.update(supplier_attrition_2=0,minimum_placement_quantity=1,effective_purchase_quantity=q,effective_cost_usd=q*0.1)
        for ref in g["references"]:
            x=rows[ref]; x.update(manufacturer="FIXTURE",mpn="FIXTURE"+str(i),sku="FIXTURE"+str(i),datasheet_url="fixture",datasheet_revision="fixture",package_verified=True,assembly_verified=True,order_evidence="fixture",observed_at=now.isoformat(),assembly_path="SMT",jlcpcb_url="fixture",assembly_stock_verified=True,assembly_class="Basic",catalogue_eligibility="fixture",attrition_verified=True,assembly_stock=q,moq=1,multiple=1,price_breaks=[{"quantity":1,"unit_usd":0.1}])
    assert not check(v,now), check(v,now)
    ref=v["groups"][0]["references"][0]
    for field,bad in [("observed_at",None),("assembly_stock",0),("assembly_stock_verified",False),("assembly_verified",False),("sku",None),("attrition_verified",False)]:
        w=copy.deepcopy(v); next(r for r in w["references"] if r["reference"]==ref)[field]=bad
        assert check(w,now), field
    w=copy.deepcopy(v);w["groups"][0]["supplier_attrition_2"]=None
    assert check(w,now)
    w=copy.deepcopy(v);w["groups"][0]["references"].pop()
    assert check(w,now)
    print("synthetic procurement positive and 8 negative fixtures PASS (not supplier evidence)",file=sys.stderr)

def main():
    d=json.loads((ROOT/"procurement-005d.json").read_text())
    now=datetime.datetime.now(datetime.timezone.utc)
    selftest(d,now)
    issues=check(d,now)
    print(json.dumps({"revision":d["revision"],"reference_boards":2,"comparison_boards":5,"fitted":sum(r["fitted_B_MEM"] for r in d["references"]),"findings":issues,"disposition":"HOLD" if issues else "PASS"},indent=2))
    return int(bool(issues) != ("--expect-hold" in sys.argv))
if __name__=="__main__": sys.exit(main())
