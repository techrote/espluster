"""Route only engineering QMI paths using a conservative grid and exact pad escapes.

KiCad DRC and witness verification, not this grid's geometry, are authoritative.
Inner 1 remains the uninterrupted signal return reference except via antipads.
Inner 2 is reserved for power; B.Cu is available for explicit crossovers.
"""
import heapq
import math

import numpy as np
import pcbnew as k

from layout import add_track, pt

WIDTH = .15
CLEARANCE = .22
VIA_DIAMETER = .65
STEP = .1
LAYERS = (k.F_Cu, k.B_Cu)
COST = ((1, 0, 10), (-1, 0, 10), (0, 1, 10), (0, -1, 10),
        (1, 1, 14), (-1, 1, 14), (1, -1, 14), (-1, -1, 14))
# Local corridor limits, well inside the board edges. Coordinates are 0.1 mm.
X0, X1, Y0, Y1 = 440, 780, 373, 905


def mm(p):
    return p.x / 1e6, p.y / 1e6


def grid(xy):
    return tuple(round(value / STEP) for value in xy)


def real(p):
    return p[0] * STEP, p[1] * STEP


def stamp_rect(mask, box, radius):
    ax, ay, bx, by = box
    minx, maxx = math.ceil((ax-radius)/STEP), math.floor((bx+radius)/STEP)
    miny, maxy = math.ceil((ay-radius)/STEP), math.floor((by+radius)/STEP)
    if maxx < X0 or maxy < Y0 or minx > X1 or miny > Y1:
        return
    xs = np.arange(max(X0, minx), min(X1, maxx)+1)
    ys = np.arange(max(Y0, miny), min(Y1, maxy)+1)
    mask[np.ix_(xs-X0, ys-Y0)] = True


def stamp_segment(mask, a, b, radius):
    xa, ya = a
    xb, yb = b
    xs = np.arange(max(X0, math.ceil((min(xa, xb)-radius)/STEP)), min(X1, math.floor((max(xa, xb)+radius)/STEP))+1)
    ys = np.arange(max(Y0, math.ceil((min(ya, yb)-radius)/STEP)), min(Y1, math.floor((max(ya, yb)+radius)/STEP))+1)
    if not len(xs) or not len(ys):
        return
    dx, dy = xb-xa, yb-ya
    x, y = (xs*STEP-xa)[:, None], (ys*STEP-ya)[None, :]
    norm2 = dx*dx+dy*dy
    t = np.clip((x*dx+y*dy)/norm2, 0, 1) if norm2 else 0
    mask[np.ix_(xs-X0, ys-Y0)] |= (x-t*dx)**2+(y-t*dy)**2 <= radius**2


def obstacles(board, net):
    shape = X1-X0+1, Y1-Y0+1
    f, b, v = (np.zeros(shape, dtype=bool) for _ in range(3))
    for fp in board.GetFootprints():
        for p in fp.Pads():
            if not any(p.IsOnLayer(layer) for layer in LAYERS):
                continue
            bounds = p.GetBoundingBox()
            box = (*mm(bounds.GetOrigin()), *mm(bounds.GetEnd()))
            # Keep drills out of all pads, including the traced net.
            stamp_rect(v, box, VIA_DIAMETER/2+CLEARANCE)
            if p.GetNetCode() == net.GetNetCode():
                continue
            for layer, mask in zip(LAYERS, (f, b)):
                if p.IsOnLayer(layer):
                    stamp_rect(mask, box, WIDTH/2+CLEARANCE)
    for item in board.GetTracks():
        a, c = mm(item.GetStart()), mm(item.GetEnd())
        via = isinstance(item, k.PCB_VIA)
        radius = (VIA_DIAMETER if via else k.ToMM(item.GetWidth())) / 2
        stamp_segment(v, a, c, radius+VIA_DIAMETER/2+CLEARANCE)
        if item.GetNetCode() == net.GetNetCode():
            continue
        for layer, mask in zip(LAYERS, (f, b)):
            if via or item.GetLayer() == layer:
                stamp_segment(mask, a, c, radius+WIDTH/2+CLEARANCE)
    return f, b, v


def shortest(f, b, via_blocked, start, end_points):
    def h(x, y):
        if len(end_points) > 1:
            return 0
        u, v = next(iter(end_points))
        dx, dy = abs(x-u), abs(y-v)
        return 10*max(dx, dy)+4*min(dx, dy)
    q, prev, score = [(h(*start), 0, (*start, 0))], {}, {(*start, 0): 0}
    f, b, via_blocked = f.tolist(), b.tolist(), via_blocked.tolist()
    masks = (f, b)
    ends = {(*p, 0) for p in end_points}
    while q:
        _, dist, state = heapq.heappop(q)
        if score[state] != dist:
            continue
        if state in ends:
            seq = [state]
            while seq[-1] in prev:
                seq.append(prev[seq[-1]])
            return seq[::-1]
        x, y, l = state
        ix, iy = x-X0, y-Y0
        blocked = masks[l]
        opts = []
        if not via_blocked[ix][iy] and not masks[1-l][ix][iy]:
            opts.append(((x, y, 1-l), 460))
        for dx, dy, cost in COST:
            nx, ny = x+dx, y+dy
            if not X0 <= nx <= X1 or not Y0 <= ny <= Y1:
                continue
            if blocked[ix+dx][iy+dy] or (dx and dy and (blocked[ix+dx][iy] or blocked[ix][iy+dy])):
                continue
            opts.append(((nx, ny, l), cost))
        for nxt, cost in opts:
            test = cost+dist
            if test < score.get(nxt, 10**10):
                score[nxt] = test
                prev[nxt] = state
                heapq.heappush(q, (test+h(*nxt[:2]), test, nxt))
    return None


def via(board, net, coord):
    v = k.PCB_VIA(board)
    v.SetPosition(pt(coord))
    v.SetViaType(k.VIATYPE_THROUGH)
    v.SetLayerPair(k.F_Cu, k.B_Cu)
    v.SetWidth(k.FromMM(VIA_DIAMETER))
    v.SetDrill(k.FromMM(.30))
    v.SetNet(net)
    board.Add(v)


def collapse(seq):
    yield seq[0]
    for a, b, c in zip(seq, seq[1:], seq[2:]):
        if tuple(j-i for i, j in zip(a, b)) != tuple(j-i for i, j in zip(b, c)):
            yield b
    if len(seq) > 1:
        yield seq[-1]


def router(board, nets, pins, pads):
    report = []
    front_targets = {}
    queue = []
    # Ordered fan-out. U1 top bank faces A side of the switch.
    for pin, switch in [(60,2),(59,3),(58,4),(57,5),(56,6),(55,7)]:
        queue.append((("U1",str(pin)),(0,-.95),("U3",str(switch)),(0,.95)))
    for switch, ram in [(18,1),(17,2),(16,3),(15,5),(14,6),(13,7)]:
        queue.append((("U3",str(switch)),(0,-.95),("U2",str(ram)),(0,.95 if ram <= 4 else -.95)))
    # Include escape reservations for debug/control before routing QMI.
    for pin, hdr in ((24,4),(25,5),(26,3)):
        queue.append((("U1",str(pin)),(0,.95),("J1",str(hdr)),(0,-1.3)))
    for pin, hdr in ((2,6),(3,7)):
        queue.append((("U1",str(pin)),(-.95,0),("J1",str(hdr)),(0,-1.3)))
    queue.append((("U4","4"),(.95,0),("U3","19"),(0,-.95)))
    escapes = {}
    for a, da, b, db in queue:
        for key, d in ((a, da), (b, db)):
            base = mm(pads[key][0].GetPosition())
            escapes[key] = base, real(grid((base[0]+d[0],base[1]+d[1])))

    def connect(a, offset_a, b, offset_b):
        name = pins[a]
        if name != pins[b]:
            raise ValueError((a, b, name, pins[b]))
        net = nets[name]
        aa, bb = (mm(pads[key][0].GetPosition()) for key in (a, b))
        ga, gb = [grid((p[0]+o[0], p[1]+o[1])) for p, o in ((aa, offset_a), (bb, offset_b))]
        masks = obstacles(board, net)
        f, _, v = masks
        for key, (start, stop) in escapes.items():
            if pins[key] != name:
                stamp_segment(f, start, stop, WIDTH+CLEARANCE)
                stamp_segment(v, start, stop, WIDTH/2+VIA_DIAMETER/2+CLEARANCE)
        if any(f[x-X0, y-Y0] for x, y in (ga, gb)):
            raise ValueError(f"Blocked escape {a} {b}: {ga} {gb}")
        path = shortest(*masks, ga, {gb})
        if not path:
            raise ValueError(f"Corridor routing stopped: {a} {b}")
        front_targets[name] = {p[:2] for p in path if p[2] == 0}
        segments = list(collapse(path))
        total = math.dist(aa, real(ga))+math.dist(bb, real(gb))
        vias = 0
        add_track(board, net, aa, real(ga), WIDTH)
        add_track(board, net, bb, real(gb), WIDTH)
        for p, q in zip(segments, segments[1:]):
            if p[2] != q[2]:
                if p[:2] != q[:2]:
                    raise ValueError("Nonvertical via")
                via(board, net, real(p))
                vias += 1
            else:
                add_track(board, net, real(p), real(q), WIDTH, LAYERS[p[2]])
                total += math.dist(real(p), real(q))
        report.append({"net": name, "a": a, "b": b, "length_mm": round(total, 3), "vias": vias})
    for link in queue:
        connect(*link)

    # Route each bias pad to existing connected copper. Dijkstra stops at
    # the first reachable top-layer path vertex, so it cannot add a loop
    # by tying two locations on the same track together.
    for ref in ("R3", "R4", "R5", "R6", "R7", "R8", "R13"):
        key = ref, "1"
        name = pins[key]
        net = nets[name]
        actual = mm(pads[key][0].GetPosition())
        start = grid(actual)
        masks = obstacles(board, net)
        path = shortest(*masks, start, front_targets[name])
        if not path:
            raise ValueError(f"Could not connect bias branch {key}")
        segs = list(collapse(path))
        add_track(board, net, actual, real(start), WIDTH)
        length, vias = math.dist(actual, real(start)), 0
        for p, q in zip(segs, segs[1:]):
            if p[2] != q[2]:
                via(board, net, real(p))
                vias += 1
            else:
                add_track(board, net, real(p), real(q), WIDTH, LAYERS[p[2]])
                length += math.dist(real(p), real(q))
        report.append({"net": name, "bias": ref, "length_mm": round(length, 3), "vias": vias})
    a, b = ("C20", "1"), ("U2", "8")
    name = pins[a]
    assert name == pins[b]
    u, v = (mm(pads[key][0].GetPosition()) for key in (a, b))
    add_track(board, nets[name], u, v, .30)
    report.append({"net": name, "a": a, "b": b, "length_mm": round(math.dist(u, v), 3), "vias": 0})
    return report
