#!/usr/bin/env python3
"""Assert the frozen A-MEM topology in a native KiCad XML netlist.

Run kicad-cli sch export netlist --format kicadxml --output /tmp/dual.xml
    hardware/rp2350/dual-cordwood/kicad/dual-cordwood.kicad_sch
then python tools/check_amem_netlist.py /tmp/dual.xml.

This checks electrical source connectivity and source structure. It neither
suppresses ERC nor substitutes for a routed PCB, DRC or first-article tests.
"""
import argparse
import collections
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

count = 0


def check(condition, message):
    global count
    count += 1
    if not condition:
        raise SystemExit("FAIL A-MEM: " + message)


def parse(text):
    tokens = re.findall(r'"(?:\\.|[^"\\])*"|[()]|[^\s()]+', text)
    i = 0

    def read():
        nonlocal i
        check(i < len(tokens), "truncated S-expression")
        tok = tokens[i]
        i += 1
        if tok == "(":
            result = []
            while i < len(tokens) and tokens[i] != ")":
                result.append(read())
            check(i < len(tokens), "unclosed S-expression")
            i += 1
            return result
        check(tok != ")", "unexpected close parenthesis")
        return json.loads(tok) if tok.startswith('"') else tok

    roots = []
    while i < len(tokens):
        roots.append(read())
    return roots


def children(node, tag):
    return [x for x in node if isinstance(x, list) and x and x[0] == tag]


def child(node, tag):
    matches = children(node, tag)
    check(len(matches) == 1, "expected one " + tag)
    return matches[0]


def props(symbol):
    return {x[1]: x[2] for x in children(symbol, "property")}


def walk(node):
    if isinstance(node, list):
        yield node
        for x in node:
            yield from walk(x)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("netlist", type=Path)
    ap.add_argument("--schematic-dir", type=Path,
                    default=Path(__file__).resolve().parents[1] / "kicad")
    args = ap.parse_args()
    tree = ET.parse(args.netlist).getroot()
    component_list = list(tree.find("components"))
    refs = [c.get("ref") for c in component_list]
    check(len(refs) == len(set(refs)), "duplicate native component references")
    components = {c.get("ref"): c for c in component_list}
    check({r for r, c in components.items() if c.findtext("value", "").startswith("RP2350A")} == {"U1", "U11"},
          "exactly two distinct RP2350A components")
    check({r for r, c in components.items() if c.findtext("value", "").startswith("APS6404L")} == {"U2", "U12"},
          "exactly two distinct APS6404L components")
    check(not any("3245" in c.findtext("value", "")
                  for c in component_list), "inherited octal switch must be absent")
    nets = []
    by_pin = {}
    for n in tree.find("nets"):
        nodes = {(p.get("ref"), p.get("pin")) for p in n.findall("node")}
        nets.append((n.get("name"), nodes))
        for p in nodes:
            check(p not in by_pin, "pin occurs in multiple nets: " + repr(p))
            by_pin[p] = len(nets) - 1

    def at(ref, pin):
        key = (ref, str(pin))
        check(key in by_pin, "missing native net node " + repr(key))
        return by_pin[key]

    def joined(*pins):
        ids = [at(r, p) for r, p in pins]
        check(len(set(ids)) == 1, "expected joined pins " + repr(pins))
        return ids[0]

    all_uuids = []
    tile_sources = []
    for tile, (rp, ram, ldo, j, prefix) in enumerate([
            ("U1", "U2", "U3", "J301", 0), ("U11", "U12", "U13", "J302", 100)]):
        def r(n):
            return "R" + str(prefix + n)

        def c(n):
            return "C" + str(prefix + n)

        swd, swc, req, sup, rail, logic = ("U" + str(i + tile * 10) for i in (4, 5, 6, 7, 8, 9))
        fixture = "J" + str(601 + tile)
        inv, cyc, win, sess, gate2, ng, nand, latch, sup33 = ("U"+str(51+tile*10+i) for i in range(9))
        arm, edge, started, ns, nf, merge, armed, ni, done, final = ("U"+str(101+tile*10+i) for i in range(10))
        qmi = [(60, 1, r(3), swc, 2, 3), (56, 6, r(4), swc, 5, 6),
               (57, 5, r(5), swd, 2, 3), (59, 2, r(6), swd, 5, 6),
               (58, 3, r(7), swd, 9, 8), (55, 7, r(8), swd, 12, 11)]
        indexes = []
        for rp_pin, ram_pin, pull, switch, source, drain in qmi:
            driver, driver_pin = (inv,4) if rp_pin==60 else (rp,rp_pin)
            src = joined((driver, driver_pin), (switch, source))
            dst = joined((ram, ram_pin), (pull, 1), (switch, drain))
            check(nets[src][1] == {(driver, str(driver_pin)), (switch, str(source))}, "exact processor net")
            check(nets[dst][1] == ({(ram, str(ram_pin)), (pull, "1"), (switch, str(drain))} | ({(ni,"3")} if ram_pin==1 else set())), "exact memory net")
            indexes.extend([src, dst])
        check(len(set(indexes)) == 12, "six independent isolated QMI paths")
        for ref in (swd, swc):
            check(components[ref].findtext("value") == "TMUX1511PWR", "exact switch")
            joined((ref, 14), (ram, 8))
            joined((ref, 7), (ram, 4))
        joined((final, 4), (rp, 37), (r(11), 1),
               *((swd, p) for p in (1, 4, 10, 13)), (swc, 1), (swc, 4))
        joined((rp, 4), (r(9), 1), (req, 3))
        joined((rp, 5), (r(10), 1), (fixture, 1), (req, 6))
        joined((rp, 36), (sup, 1), (r(13), 1), (rail, 3))
        joined((req, 4), (logic, 3))
        joined((rail, 4), (logic, 6))
        joined((rp, 26), (rail, 6))
        joined((ram, 8), (sup, 5), (c(23), 1), (c(24), 1))
        joined((ldo, 1), (sup, 6), (logic, 5), (req, 5), (rail, 5), (r(13), 2), (c(25), 1), (c(26), 1), (c(27), 1), (c(28), 1))
        joined((ram, 4), (sup, 2), (fixture, 2),
               *((gate, p) for gate in (req, rail, logic) for p in (1, 2)),
               *((swc, p) for p in (8, 9, 10, 11, 12, 13)),
               *((r(p), 2) for p in (9, 10, 11)),
               *((c(p), 2) for p in (23, 24, 25, 26, 27, 28)))
        for gate in (req, rail, logic):
            check(components[gate].findtext("value") == "SN74LVC1G97DBVR", "exact gate")
        check(components[sup].findtext("value") == "TPS3808G18DBVR", "exact supervisor")
        joined((logic,4),(sess,3))
        joined((sess,4),(armed,3))
        joined((armed,4),(gate2,3))
        joined((gate2,4),(final,3))
        joined((arm,5),(armed,6))
        joined((win,6),(gate2,6),(rp,43))
        joined((cyc,6),(win,1),(rp,42),(gate2,1))
        joined((rp,40),(cyc,1),(r(15),1))
        joined((rp,2),(inv,2),(nand,1),(r(14),1))
        joined((final,4),(ng,2))
        joined((ng,4),(nand,3))
        joined((nand,4),(merge,3))
        joined((nf,4),(merge,6))
        joined((merge,4),(latch,7))
        joined((latch,3),(sess,6),(r(18),1))
        joined((latch,5),(rp,41))
        joined((latch,6),(sup,1),(sup33,1),(nand,6),(arm,6),(started,6),(nf,6))
        joined((cyc,3),(r(16),1))
        joined((win,3),(r(17),1))
        joined((ldo,1),(sup,3),(sup33,3),(sup33,5),(sup33,6),
               (cyc,5),(win,5),(sess,5),(gate2,5),(ng,5),(nand,5),(latch,8),
               *((c(p),1) for p in range(30,38)))
        joined((ram,8),(inv,5),(c(29),1))
        joined((ram,4),(inv,3),(cyc,2),(cyc,4),(win,2),(win,4),
               (sess,1),(sess,2),(gate2,2),(ng,3),(nand,2),
               (latch,1),(latch,2),(latch,4),(sup33,2),
               *((r(p),2) for p in range(14,19)),*((c(p),2) for p in range(29,38)))
        for ref in (cyc,win):
            check(components[ref].findtext("value")=="LTC6993IS6-1#TRPBF","nonretriggerable exact timer")
        check(components[r(16)].findtext("value")=="604k" and components[r(17)].findtext("value")=="316k","timer set resistors")
        check(components[latch].findtext("value")=="SN74LVC1G74DCUR","exact fault latch")
        check(components[sup33].findtext("value")=="TPS3808G33DBVR","exact control rail supervisor")
        joined((edge,4),(arm,1))
        joined((rp,5),(edge,3))
        joined((cyc,6),(started,1),(done,6))
        joined((started,5),(nf,1))
        joined((logic,4),(ns,2))
        joined((ns,4),(nf,3))
        joined((ram,1),(ni,3))
        joined((ram,8),(ni,1),(ni,5),(c(48),1))
        joined((ni,4),(done,1),(r(19),1))
        check(components[ni].findtext("value")=="SN74AXC1T45DBVR","memory CE witness")
        check(components[gate2].findtext("value")=="SN74LVC1G11DBVR","cycle/window three-input gate")
        joined((done,5),(rp,3))
        joined((done,3),(final,6))
        joined((ldo,1),(arm,2),(arm,7),(arm,8),(started,2),(started,7),(started,8),
               (done,2),(done,7),(done,8),(edge,5),(edge,6),(ns,5),(nf,5),(merge,5),(armed,5),(ni,6),(final,5),
               *((c(p),1) for p in range(38,48)))
        joined((ram,4),(arm,4),(started,4),(done,4),(edge,1),(edge,2),(ns,3),(nf,2),
               (merge,1),(merge,2),(armed,1),(armed,2),(ni,2),(final,1),(final,2),(r(19),2),(c(48),2),
               *((c(p),2) for p in range(38,48)))
        for ref in (arm,started,done):
            check(components[ref].findtext("value")=="SN74LVC1G74DCUR","exact interlock latch")
        v18 = joined((rp, 54), (ram, 8), (ldo, 5), (r(3), 2),
                     (c(6), 1), (c(19), 1), (c(20), 1))
        tile_sources.append(v18)
        v33 = joined((j, 1), (ldo, 1), (ldo, 3), (r(12), 2),
                     *((rp, p) for p in [1, 11, 20, 30, 38, 44, 45, 49, 53]))
        gnd = joined((j, 5), (ldo, 2), (ram, 4), (rp, 47), (rp, 61),
                     *((r(p), 2) for p in range(4, 9)))
        check(v18 != v33 and v18 != gnd and v33 != gnd, "rail isolation")
        joined((j, 2), (rp, 24))
        joined((j, 3), (rp, 25))
        joined((j, 4), (rp, 26), (r(12), 1))
        check(at("U1" if tile else "U11", 26) != at(rp, 26), "independent RUN nets")
        inductor = "L11" if tile else "L1"
        joined((rp, 48), (inductor, 1))
        joined((rp, 6), (rp, 23), (rp, 39), (rp, 50), (inductor, 2))
        joined((rp, 46), (r(1), 2))
        joined((r(1), 1), (j, 1))
        check(components[c(20)].findtext("value") == "1uF", "PSRAM local 1uF capacitor")
        check(components[c(19)].findtext("value") == "100nF", "PSRAM local 100nF capacitor")
        check(components[ram].findtext("footprint") == "Package_SO:SOIC-8_3.9x4.9mm_P1.27mm",
              "SN 150mil package footprint candidate")
        text = (args.schematic_dir / ("m%d.kicad_sch" % tile)).read_text()
        roots = parse(text)
        check(len(roots) == 1 and roots[0][0] == "kicad_sch", "one tile root; no ignored trailing forms")
        root = roots[0]
        check("QMI_ENABLE" not in text and "BUS_OE_N" not in text and '"QMI_ARM"' not in text,
              "obsolete enable/gate nets removed")
        nc = {tuple(map(float, child(n, "at")[1:3])) for n in children(root, "no_connect")}
        check((96.52,107.95) in nc,"dedicated ROM CS0 explicitly unconnected")
        for placed in children(root, "symbol"):
            project = child(child(placed, "instances"), "project")
            path = child(project, "path")
            expected = "/7d000000-0000-4000-8000-000000000001/7d000000-0000-4000-8000-0000000000" + ("20" if tile else "10")
            check(project[1] == "dual-cordwood" and path[1] == expected,
                  "correct tile project/hierarchy path")
        for n in walk(root):
            if n and n[0] == "uuid":
                all_uuids.append(n[1])
    check(tile_sources[0] != tile_sources[1], "two independent local 1V8 domains")
    debug_roots = parse((args.schematic_dir / "debug-recovery.kicad_sch").read_text())
    check(len(debug_roots) == 1 and debug_roots[0][0] == "kicad_sch", "debug source has one complete root")
    debug = debug_roots[0]
    check({props(n)["Reference"] for n in children(debug, "symbol")} == {"J301", "J302"}, "both debug headers are inside root")
    for n in walk(debug):
        if n and n[0] == "uuid":
            all_uuids.append(n[1])
    check(len(all_uuids) == len(set(all_uuids)), "unique tile/debug object UUIDs")
    print("PASS native A-MEM: 2 independent RP/PSRAM domains, 12 isolated QMI paths, static rails, SWD/RUN, source references and reserved GPIO")
    print("Source/netlist evidence only; run unsuppressed ERC and later PCB/physical qualification separately.")


if __name__ == "__main__":
    main()
