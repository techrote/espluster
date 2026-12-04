#!/usr/bin/env python3
"""Independent conditional arithmetic and ideal-event model. No electrical admission."""
import argparse
from dataclasses import dataclass, field
from fractions import Fraction as F
from itertools import product
from pathlib import Path
import hashlib
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
CAT = json.loads((ROOT / "interlock-005b-timing-catalogue.json").read_text())

def ceildiv(a, b):
    return (a+b-1)//b

def f(x):
    return F(str(x))

def pulse(r):
    return F(1000*r,50000)

def corners(r):
    t=pulse(r)
    return [t*(1+e*f(CAT["timer"]["timer_fractional_error"]))*
            (1+d*f(CAT["timer"]["resistor_fractional_allocation"]))
            for e,d in product((-1,1),repeat=2)]

@dataclass
class Tile:
    """Ideal stable Boolean events only; no simultaneous-event ordering asserted."""
    pg: bool=False
    permit: bool=False
    run: bool=True
    request: bool=False
    armed: bool=False
    started: bool=False
    fault: bool=False
    cycle: bool=False
    window: bool=False
    done: bool=False
    select: bool=False
    ce_low: bool=False
    tickets: int=0
    completed: int=0
    epoch: int=0
    published: list=field(default_factory=list)
    @property
    def session(self):
        return self.pg and self.run and self.permit and self.request
    @property
    def gate(self):
        return self.session and self.armed and self.cycle and self.window and not self.fault and not self.done
    def evaluate(self):
        if self.pg and ((self.started and not self.session) or (self.select and not self.gate)):
            self.fault=True
        new=self.select and self.gate
        if self.ce_low and not new and self.cycle:
            self.done=True
        self.ce_low=new
        if self.fault:
            self.epoch=0
    def power(self,on):
        self.pg=on
        if not on:
            self.armed=self.started=self.fault=self.cycle=self.window=self.done=False
            self.epoch=0
        self.evaluate()
    def permission(self,on):
        if on and not self.permit and self.pg:
            self.armed=True
        self.permit=on
        self.evaluate()
    def ticket(self):
        if self.cycle:
            return False
        self.cycle=self.window=True
        self.done=False
        self.started=True
        self.tickets+=1
        self.evaluate()
        return self.gate
    def set_select(self,on):
        self.select=on
        self.evaluate()
    def expire_window(self):
        self.window=False
        self.evaluate()
    def expire_cycle(self):
        self.cycle=self.window=self.done=False
        self.evaluate()
    def publish(self,epoch):
        if epoch and epoch==self.epoch and self.done and not self.fault and not self.ce_low:
            self.published.append(epoch)
            self.completed+=1
            return True
        return False

def ready(epoch):
    a=Tile()
    a.power(True);a.permission(True);a.request=True;a.epoch=epoch;a.evaluate()
    return a

def scenarios():
    n=0
    for expiry in ("normal","timeout","run_loss","permit_loss","request_loss","rail_loss"):
        for retries in range(5):
            a=ready(7);b=ready(8)
            assert a.ticket();a.set_select(True);assert a.ce_low
            for _ in range(retries):
                assert not a.ticket()
            assert b.ticket();b.set_select(True);assert b.ce_low
            if expiry=="normal":
                a.set_select(False);assert a.done and not a.gate
                assert a.publish(7)
                a.set_select(True)
                assert a.fault and not a.ce_low
            elif expiry=="timeout":
                a.expire_window()
            elif expiry=="run_loss":
                a.run=False;a.evaluate()
            elif expiry=="permit_loss":
                a.permission(False)
            elif expiry=="request_loss":
                a.request=False;a.evaluate()
            else:
                a.power(False)
            assert not a.ce_low and not a.publish(7)
            assert b.ce_low and not b.fault
            b.set_select(False);assert b.publish(8)
            a.set_select(False);a.expire_cycle()
            assert not a.publish(7)
            n+=1
    # Stuck-high permit across power cycle is not a fresh authorization edge.
    a=ready(9);a.power(False);a.power(True);assert not a.armed
    assert not a.ticket()
    n+=1
    # With no observed reset signal and an already asserted CS1, the
    # independent timer bounds exposure, but cannot prove ROM clocks absent.
    counter=ready(10);assert counter.ticket()
    counter.set_select(True);assert counter.ce_low
    # Internal reset with retained GPIOs leaves stable Boolean inputs unchanged.
    assert counter.ce_low
    return n

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--output",required=True,type=Path)
    args=ap.parse_args()
    assert CAT["admitted"] is False
    assert CAT["part"]["extended_grade_admitted"] is False
    assert all(CAT["allocations_ns"][k] is None for k in
        ("guaranteed_normal_non_wire","guaranteed_complete_cutoff","guaranteed_reset_ordering"))
    lo,hi=CAT["clocks"]["sys_hz"]
    points={lo,hi}
    for target in (CAT["clocks"]["direct_ceiling_hz"], CAT["clocks"]["mapped_request_hz"]):
        for i in range(1,16):
            points.update(x for x in (target*i-1,target*i,target*i+1) if lo<=x<=hi)
    wins=corners(CAT["timer"]["window_r_ohm"])
    cycles=corners(CAT["timer"]["cycle_r_ohm"])
    allocation=CAT["allocations_ns"]
    rows=[]
    checks=0
    for t in CAT["transactions"]:
        count=t["prefix_bits"]+t["address_bits"]//t.get("address_width",1)+t["dummy_clocks"]+t["data_bits"]//t["data_width"]
        assert count==t["wire_clocks"],t
        target=CAT["clocks"]["direct_ceiling_hz"] if t["mode"]=="direct_serial" else CAT["clocks"]["mapped_request_hz"]
        clocks=[F(s,ceildiv(s,target)) for s in sorted(points)]
        wire=F(count*1000000000,min(clocks))
        normal=wire+allocation["normal_total_non_wire"]
        margin=min(wins)-normal
        for w,c,s in product(wins,cycles,points):
            cutoff=w+allocation["cutoff_after_window"]
            gap=c-w-allocation["cutoff_after_window"]-allocation["inter_timer_skew_and_release"]
            assert cutoff<CAT["part"]["ce_max_ns"]
            assert gap>CAT["part"]["ce_min_high_ns"]
            if t["profile"]=="candidate":
                assert F(count*1000000000*ceildiv(s,target),s)+allocation["normal_total_non_wire"]<w
            checks+=1
        rows.append(dict(name=t["name"],profile=t["profile"],min_hz=float(min(clocks)),max_hz=float(max(clocks)),
            worst_wire_ns=float(wire),conditional_total_ns=float(normal),conditional_earliest_guard_margin_ns=float(margin)))
    assert rows[-1]["conditional_earliest_guard_margin_ns"]<0
    report=dict(status="CONDITIONAL_MODEL_PASS_ELECTRICAL_HOLD",source=subprocess.check_output(["git","rev-parse","HEAD"],text=True).strip(),
        catalogue_sha256=hashlib.sha256((ROOT/"interlock-005b-timing-catalogue.json").read_bytes()).hexdigest(),
        windows_ns=[float(min(wins)),float(max(wins))],cycles_ns=[float(min(cycles)),float(max(cycles))],
        allocated_max_ce_ns=float(max(wins)+allocation["cutoff_after_window"]),
        allocated_min_high_ns=float(min(cycles)-max(wins)-allocation["cutoff_after_window"]-allocation["inter_timer_skew_and_release"]),
        corner_combinations=checks,ideal_event_cases=scenarios(),transactions=rows,
        counterexamples=[
            "Unobserved internal reset with retained CS1/request during a window can permit ROM CS0 clock/DQ activity before cutoff.",
            "Two select edges inside completion feedback propagation can evade ideal-event exclusion.",
            "Unknown analog cutoff or timer start/rearm delay invalidates allocated bound.",
            "Open RSET or failed timer/switch is outside healthy-component timing; no single-fault guarantee.",
            "Rail ramp can leave logic below specified operating region; Boolean PG is not proof.",
            "32-byte cache line misses earliest guard; extended 3us grade misses cutoff."
        ],physical="NOT_RUN",electrical_admitted=False)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))

if __name__=="__main__":
    main()
