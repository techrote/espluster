#!/usr/bin/env python3
"""KiCad 10 layout seed for isolated MT-A0, never an order package."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET

import pcbnew as k

ROOT = Path(__file__).resolve().parents[1]
BOX = (40, 34, 83, 92)
PLACE = {
    "U1": (61, 66, 0), "U2": (61, 44.0, 90), "U3": (61, 54.6, 90),
    "U4": (52, 55.5, 0), "U5": (70.8, 47, 0),
    "J1": (47.0, 89, 90), "J2": (46.5, 52.5, 0),
    "J3": (42.5, 59, 0), "J4": (80.5, 59, 0),
    "L1": (65.95, 60.8, 90), "Y1": (57, 75, 0),
    "R1": (72, 64.0, 180), "R2": (60.7, 75.5, 180),
    "R3": (55.9, 49.7, 180), "R4": (62.25, 37.9, 0),
    "R5": (66, 41.3, 0), "R6": (54, 47.0, 90),
    "R7": (66.4, 49.2, 0), "R8": (59.2, 38.0, 0),
    "R9": (50, 58, 0), "R10": (47.5, 60.2, 90),
    "R11": (54.9, 55, 90), "R12": (63, 77.2, 90),
    "R13": (53.8, 59.8, 90),
    "C1": (53.9, 76.4, 90), "C2": (60, 78, 0),
    "C3": (68.8, 43.5, 0), "C4": (68.9, 61.85, 90),
    "C5": (70.6, 67.1, 180), "C6": (74.1, 46, 90),
    "C7": (67.15, 55.0, 0), "C8": (54.9, 65.2, 0),
    "C9": (61, 72.5, 90), "C10": (67.0, 67.2, 0),
    "C11": (54.75, 62.25, 0), "C12": (54.9, 68.5, 0),
    "C13": (57, 71.3, 90), "C14": (64.6, 72.2, 90),
    "C15": (66.7, 68.7, 0), "C16": (73.3, 68.7, 90),
    "C17": (70.4, 57, 180), "C18": (69.5, 70.7, 0),
    "C19": (56.1, 59.7, 180), "C20": (56.0, 41.525, 180),
    "C21": (68.25, 51.5, 0), "C22": (50.8, 51.5, 0),
}


def pt(xy):
    return k.VECTOR2I(*(round(n * 1_000_000) for n in xy))


def add_track(board, net, a, b, width, layer=k.F_Cu):
    if pt(a) == pt(b):
        return
    t = k.PCB_TRACK(board)
    t.SetStart(pt(a))
    t.SetEnd(pt(b))
    t.SetWidth(k.FromMM(width))
    t.SetLayer(layer)
    t.SetNet(net)
    board.Add(t)


def setup(xml, libraries):
    doc = ET.parse(xml)
    board = k.BOARD()
    board.SetCopperLayerCount(4)
    netdefs, pins, pads = {}, {}, {}
    for net in doc.findall("nets/net"):
        n = net.attrib["name"]
        item = k.NETINFO_ITEM(board, n)
        board.Add(item)
        netdefs[n] = item
        for node in net.findall("node"):
            key = node.attrib["ref"], node.attrib["pin"]
            if key in pins:
                raise ValueError(key)
            pins[key] = n

    refs = set()
    for comp in doc.findall("components/comp"):
        ref = comp.attrib["ref"]
        refs.add(ref)
        lib, name = comp.findtext("footprint").split(":", 1)
        rootlib = ROOT if lib == "MemTileFootprints" else libraries
        fp = k.FootprintLoad(str(rootlib / f"{lib}.pretty"), name)
        if fp is None:
            raise ValueError(f"Footprint not found: {lib}:{name}")
        board.Add(fp)
        fp.SetFPID(k.LIB_ID(lib, name))
        fp.SetReference(ref)
        fp.SetValue(comp.findtext("value"))
        x, y, angle = PLACE[ref]
        fp.SetPosition(pt((x, y)))
        fp.SetOrientationDegrees(angle)
        fp.Reference().SetVisible(False)
        path = k.KIID_PATH()
        for stamp in (comp.find("sheetpath").attrib["tstamps"] + comp.findtext("tstamps")).split("/"):
            if stamp:
                path.append(k.KIID(stamp))
        fp.SetPath(path)
        for pad in fp.Pads():
            key = ref, pad.GetNumber()
            if key not in pins:
                if pad.IsOnCopperLayer():
                    raise ValueError(f"No schematic pin: {key}")
                continue
            pad.SetNet(netdefs[pins[key]])
            pads.setdefault(key, []).append(pad)
    assert refs == set(PLACE) == {r for r, _ in pads}
    assert pins.keys() == pads.keys()
    return board, netdefs, pins, pads


def finish(board, netdefs):
    x0, y0, x1, y1 = BOX
    corners = ((x0, y0), (x1, y0), (x1, y1), (x0, y1))
    for a, b in zip(corners, corners[1:] + corners[:1]):
        edge = k.PCB_SHAPE(board)
        edge.SetShape(k.SHAPE_T_SEGMENT)
        edge.SetStart(pt(a))
        edge.SetEnd(pt(b))
        edge.SetLayer(k.Edge_Cuts)
        edge.SetWidth(k.FromMM(.05))
        board.Add(edge)
    gnd = netdefs[next(n for n in netdefs if n.strip("/") == "GND")]
    zone = k.ZONE(board)
    zone.SetLayer(k.In1_Cu)
    zone.SetNet(gnd)
    zone.SetLocalClearance(k.FromMM(.22))
    zone.SetMinThickness(k.FromMM(.2))
    # Solid provisional reference plane; connection strategy and current
    # return geometry need review before production boards.
    zone.SetPadConnection(k.ZONE_CONNECTION_FULL)
    poly = zone.Outline()
    poly.NewOutline()
    for vertex in corners:
        poly.Append(pt(vertex))
    board.Add(zone)
    for msg, pos in (
        ("MT-A0 F0 - HOLD", (61, 35.5)), ("ARM OPEN", (46.5, 49.5)),
        ("3V3 ONLY / SWD", (61, 86.2)), ("DO NOT FAB", (72, 83.6)),
    ):
        label = k.PCB_TEXT(board)
        label.SetText(msg)
        label.SetPosition(pt(pos))
        label.SetTextThickness(k.FromMM(.14))
        label.SetTextSize(pt((1.0, 1.0)))
        label.SetLayer(k.F_SilkS)
        board.Add(label)
    board.BuildConnectivity()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xml", type=Path)
    parser.add_argument("board", type=Path)
    parser.add_argument("--libraries", type=Path, default=Path("/usr/share/kicad/footprints"))
    parser.add_argument("--route", type=Path, help="Route the QMI corridor and write its report")
    args = parser.parse_args()
    board, nets, pins, pads = setup(args.xml, args.libraries)
    if args.route:
        from route_corridor import router
        import json
        report = router(board, nets, pins, pads)
        args.route.write_text(json.dumps(report, indent=2) + "\n")
    finish(board, nets)
    if not k.SaveBoard(str(args.board), board):
        raise RuntimeError("Could not save board")


if __name__ == "__main__":
    main()
