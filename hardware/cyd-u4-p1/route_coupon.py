#!/usr/bin/env python3
"""Generate the separate-clock wired test coupon from a KiCad XML netlist."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET

import pcbnew as k

ROOT = Path(__file__).resolve().parent
PLACEMENT = {
    "J1": (101.5, 105.365, 0), "J2": (101.5, 103.35, 0),
    "U1": (108, 106, 0), "R1": (106, 102, 0),
    "R2": (113.32, 106.635, 180),
    "C1": (110.475, 101.65, 90), "C2": (112.8, 101.65, 90),
}
NC = {("J1", "1"), ("J1", "6")}


def point(xy):
    return k.VECTOR2I(*(k.FromMM(c) for c in xy))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("netlist", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--libraries", type=Path, default=Path("/usr/share/kicad/footprints"))
    args = ap.parse_args()
    doc = ET.parse(args.netlist)
    board = k.BOARD()
    pcb_nets, pins, pads = {}, {}, {}

    for net in doc.findall("nets/net"):
        name = net.attrib["name"]
        live = []
        for node in net.findall("node"):
            key = node.attrib["ref"], node.attrib["pin"]
            if key in NC:
                raise ValueError(f"Prohibited flash contact {key} on {name}")
            else:
                live.append(key)
        if not live:
            continue
        netinfo = k.NETINFO_ITEM(board, name)
        board.Add(netinfo)
        pcb_nets[name] = netinfo
        for key in live:
            assert key not in pins
            pins[key] = name

    for comp in doc.findall("components/comp"):
        lib, name = comp.findtext("footprint").split(":", 1)
        libdir = ROOT if lib == "CYDMem" else args.libraries
        fp = k.FootprintLoad(str(libdir / f"{lib}.pretty"), name)
        if fp is None:
            raise RuntimeError((lib, name))
        board.Add(fp)
        fp.SetFPID(k.LIB_ID(lib, name))
        ref = comp.attrib["ref"]
        fp.SetReference(ref)
        fp.SetValue(comp.findtext("value"))
        x, y, angle = PLACEMENT[ref]
        fp.SetPosition(point((x, y)))
        fp.SetOrientationDegrees(angle)
        fp.Reference().SetVisible(False)
        path = k.KIID_PATH()
        path.append(k.KIID(comp.findtext("tstamps")))
        fp.SetPath(path)
        for pad in fp.Pads():
            key = ref, pad.GetNumber()
            assert key in pins and key not in pads
            pad.SetNet(pcb_nets[pins[key]])
            pads[key] = tuple(k.ToMM(pad.GetPosition()))
    assert set(pads) == set(pins) and not NC.intersection(pads)

    def route(name, *vertices, width=.25):
        netname = "/" + name
        points = [pads[v] if isinstance(v[0], str) else v for v in vertices]
        assert all(pins[v] == netname for v in vertices if isinstance(v[0], str))
        for u, v in zip(points, points[1:]):
            if point(u) == point(v):
                continue
            t = k.PCB_TRACK(board)
            t.SetStart(point(u))
            t.SetEnd(point(v))
            t.SetWidth(k.FromMM(width))
            t.SetLayer(k.F_Cu)
            t.SetNet(pcb_nets[netname])
            board.Add(t)

    for name, n in (("D0", "5"), ("D1", "2"), ("D2", "3"), ("D3", "7")):
        route(name, ("J1", n), ("U1", n))
    route("CE_N", ("J2", "1"), (104.78, 103.35), ("U1", "1"))
    route("CE_N", (104.78, 103.35), (104.78, 102.395), ("R1", "1"))
    route("CLK_IN", ("J2", "2"), ("R2", "1"))
    route("CLK_RAM", ("R2", "2"), ("U1", "6"))
    route("VDD33", ("R1", "2"), (107.30, 102.475), (110.425, 102.475), ("C1", "1"), width=.32)
    route("VDD33", ("C1", "1"), ("U1", "8"), width=.32)
    route("VDD33", ("C1", "1"), ("C2", "1"), ("J1", "8"), width=.32)
    route("GND", ("J1", "4"), (103.6, 107.905), ("U1", "4"), width=.35)
    via_locations = ((103.6, 107.905), (110.475, 100.0), (112.8, 100.0))
    for ref, pos in zip(("C1", "C2"), via_locations[1:]):
        route("GND", (ref, "2"), pos, width=.30)
    for pos in via_locations:
        via = k.PCB_VIA(board)
        via.SetPosition(point(pos))
        via.SetViaType(k.VIATYPE_THROUGH)
        via.SetLayerPair(k.F_Cu, k.B_Cu)
        via.SetWidth(k.FromMM(.65))
        via.SetDrill(k.FromMM(.3))
        via.SetNet(pcb_nets["/GND"])
        board.Add(via)

    rect = ((100, 99), (117, 99), (117, 112), (100, 112))
    for start, end in zip(rect, rect[1:] + rect[:1]):
        edge = k.PCB_SHAPE(board)
        edge.SetShape(k.SHAPE_T_SEGMENT)
        edge.SetStart(point(start))
        edge.SetEnd(point(end))
        edge.SetLayer(k.Edge_Cuts)
        edge.SetWidth(k.FromMM(.05))
        board.Add(edge)

    zone = k.ZONE(board)
    zone.SetLayer(k.B_Cu)
    zone.SetNet(pcb_nets["/GND"])
    zone.SetLocalClearance(k.FromMM(.25))
    zone.SetMinThickness(k.FromMM(.25))
    zone.SetPadConnection(k.ZONE_CONNECTION_FULL)
    boundary = zone.Outline()
    boundary.NewOutline()
    for vertex in rect:
        boundary.Append(point(vertex))
    board.Add(zone)

    for label, pos in [
        ("CE", (102.95, 103.35)), ("D1", (102.95, 104.8)),
        ("D2", (102.95, 106.05)), ("G", (102.95, 108.65)),
        ("3V3", (115.0, 100.1)), ("D3", (114.2, 104.55)),
        ("K", (116.57, 106.635)), ("D0", (114.2, 108.75)),
        ("CYD-U4 WIRED P1 - HOLD", (108.5, 110.7)),
    ]:
        t = k.PCB_TEXT(board)
        t.SetText(label)
        t.SetLayer(k.F_SilkS)
        t.SetPosition(point(pos))
        t.SetTextSize(point((.80, .80)))
        t.SetTextThickness(k.FromMM(.12))
        board.Add(t)
    board.BuildConnectivity()
    if not k.SaveBoard(str(args.output), board):
        raise RuntimeError("Cannot write PCB")


if __name__ == "__main__":
    main()
