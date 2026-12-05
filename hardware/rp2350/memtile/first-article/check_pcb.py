#!/usr/bin/env python3
"""Independently verify routed net witnesses alongside whole-board native DRC."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import xml.etree.ElementTree as ET

import pcbnew as k


def gid(point):
    # Rounded to micrometres for precise endpoint and collinear tee witnesses.
    return round(point.x/1000), round(point.y/1000)


def covers(a, b, p):
    return (min(a[0], b[0]) <= p[0] <= max(a[0], b[0]) and
            min(a[1], b[1]) <= p[1] <= max(a[1], b[1]) and
            (b[0]-a[0])*(p[1]-a[1]) == (b[1]-a[1])*(p[0]-a[0]))


def islands(board, name, terminals, plated=()):
    segs, vias = [], set()
    candidates = {k.F_Cu: set(terminals), k.B_Cu: set(plated), k.In2_Cu: set(plated)}
    for t in board.GetTracks():
        if str(t.GetNetname()) != name:
            continue
        a, b = gid(t.GetStart()), gid(t.GetEnd())
        if isinstance(t, k.PCB_VIA):
            vias.add(a)
            for v in candidates.values():
                v.add(a)
        else:
            layer = t.GetLayer()
            segs.append((layer, a, b))
            candidates[layer].update((a, b))

    linked = defaultdict(set)
    def edge(a, b):
        linked[a].add(b)
        linked[b].add(a)

    for layer, a, b in segs:
        for p in candidates[layer]:
            if covers(a, b, p):
                edge((layer, a), (layer, p))
    for p in vias | set(plated):
        edge((k.F_Cu, p), (k.B_Cu, p))
        edge((k.F_Cu, p), (k.In2_Cu, p))

    src, *dst = [(k.F_Cu, p) for p in terminals]
    reached, todo = {src}, [src]
    while todo:
        for node in linked[todo.pop()] - reached:
            reached.add(node)
            todo.append(node)
    if not set(dst) <= reached:
        raise ValueError(f"Incomplete routed witness: {name}")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("netlist", type=Path)
    ap.add_argument("board", type=Path)
    ap.add_argument("drc", type=Path)
    args = ap.parse_args()
    board = k.LoadBoard(str(args.board))
    assert board.GetCopperLayerCount() == 4
    assert any(z.GetLayer() == k.In1_Cu and str(z.GetNetname()).strip("/") == "GND" for z in board.Zones())
    assert any(z.GetLayer() == k.In2_Cu and str(z.GetNetname()).strip("/") == "V3V3" for z in board.Zones())
    assert all(t.GetLayer()!=k.In1_Cu for t in board.GetTracks() if not isinstance(t,k.PCB_VIA))

    doc = ET.parse(args.netlist)
    expect = {(node.get("ref"), node.get("pin")): net.get("name")
              for net in doc.findall("nets/net") for node in net.findall("node")}
    footprints = {fp.GetReference(): fp for fp in board.GetFootprints()}
    assert set(footprints) == {x.get("ref") for x in doc.findall("components/comp")}
    actual, loc = {}, {}
    for ref, f in footprints.items():
        for p in f.Pads():
            if not p.GetNumber():
                assert not p.IsOnLayer(k.F_Cu)
                continue
            key = ref, p.GetNumber()
            if key in actual:
                raise ValueError(f"Duplicate physical pad {key}")
            loc[key] = gid(p.GetPosition())
            actual[key] = str(p.GetNetname())
    if actual != expect:
        raise ValueError(f"PCB/XML mismatch: {sorted(set(actual.items()) ^ set(expect.items()))}")

    for i, (cpu, ram, signal, bias) in enumerate(zip(
        (60, 59, 58, 57, 56, 55), (1, 2, 3, 5, 6, 7),
        ("CS", "D1", "D2", "D0", "CLK", "D3"), ("R3", "R6", "R7", "R5", "R4", "R8"),
    )):
        q0, q1 = ("U1", str(cpu)), ("U3", str(2+i))
        m0, m1, m2 = ("U3", str(18-i)), ("U2", str(ram)), (bias, "1")
        q, m = expect[q0], expect[m0]
        assert q.rsplit("/",1)[-1] == "Q_"+signal and m.rsplit("/",1)[-1] == "M_"+signal
        assert expect[q1] == q and expect[m1] == expect[m2] == m and q != m
        q_pads = [loc[q0], loc[q1]]
        if signal == "CS":
            assert expect[("R13","1")] == q
            q_pads.append(loc[("R13","1")])
        islands(board, q, q_pads)
        islands(board, m, [loc[m0], loc[m1], loc[m2]])
    ram_rail = expect[("U2","8")]
    assert expect[("C20","1")] == ram_rail
    islands(board, ram_rail, [loc[("U2","8")], loc[("C20","1")]])

    # The hand-fit bypass must retain solderable lands without ever getting
    # an automated placement or paste opening. Verify actual board geometry.
    bypass = footprints["C20"]
    assert bypass.GetAttributes() & k.FP_EXCLUDE_FROM_POS_FILES
    assert bypass.GetAttributes() & k.FP_SMD
    lands = {p.GetNumber(): p for p in bypass.Pads()}
    assert set(lands) == {"1", "2"}
    for pad in lands.values():
        assert pad.IsOnLayer(k.F_Cu) and pad.IsOnLayer(k.F_Mask)
        assert not pad.IsOnLayer(k.F_Paste)
        assert pad.GetShape() == k.PAD_SHAPE_RECT
        assert gid(pad.GetSize()) == (1525, 1600)
        assert pad.GetOrientationDegrees() % 180 == 0
    assert lands["1"].GetPosition().x - lands["2"].GetPosition().x == k.FromMM(2.175)
    assert lands["1"].GetPosition().y == lands["2"].GetPosition().y
    # Short direct local power leg, despite accepting longer capacitor bodies.
    assert lands["1"].GetPosition().y == k.FromMM(41.525)
    assert abs(loc[("C20","1")][0] - loc[("U2","8")][0]) <= 2100
    for via in (t for t in board.GetTracks() if isinstance(t, k.PCB_VIA)):
        for pad in lands.values():
            assert not pad.HitTest(via.GetPosition(), via.GetDrillValue() // 2)

    debug = (("U1","24","J1","4"), ("U1","25","J1","5"),
             ("U1","26","J1","3"), ("U1","2","J1","6"),
             ("U1","3","J1","7"), ("U4","4","U3","19"))
    for a, p, b, q in debug:
        start, end = (a,p), (b,q)
        assert expect[start] == expect[end]
        islands(board, expect[start], [loc[start], loc[end]], [loc[end]] if b=="J1" else [])

    native = json.loads(args.drc.read_text())
    assert not native["violations"] and not native["schematic_parity"], "Unexpected native CAD findings"
    outstanding = native["unconnected_items"]
    assert not outstanding, f"Native DRC reports {len(outstanding)} open items"
    print(json.dumps({
        "disposition": "NATIVE CAD PASS; PCBA ORDER AND POWER HOLD",
        "board_footprints": len(footprints),
        "matched_native_pads": len(actual),
        "routed_qmi_groups": 12,
        "qmi_bias_branches": 7,
        "swd_run_uart_oe_paths": len(debug),
        "local_ram_bypass_power_leg": "CONNECTED",
        "local_ram_bypass_hand_fit": "0603/0805/1206; no paste or automated placement",
        "native_layout_violations_excluding_opens": 0,
        "schematic_parity_issues": 0,
        "unconnected_items": len(outstanding),
    }, indent=2))


if __name__ == "__main__":
    main()
