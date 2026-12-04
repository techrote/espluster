#!/usr/bin/env python3
"""Attempt L2 ground plane on a separately saved, reloadable native draft.

Never modify the route checkpoint. Save candidate only after successful fill.
A process crash or incomplete fill is a qualification failure, not a waiver.
"""
import argparse
from pathlib import Path
import pcbnew as k

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("source",type=Path)
    p.add_argument("candidate",type=Path)
    a=p.parse_args()
    assert a.source.resolve()!=a.candidate.resolve()
    board=k.LoadBoard(str(a.source))
    assert board.GetCopperLayerCount()==4
    assert not list(board.Zones()), "expected unfilled route checkpoint"
    net=board.FindNet("GND")
    assert net and net.GetNetCode()>0
    print("Reloaded route checkpoint",flush=True)
    z=k.ZONE(board); z.SetLayer(k.In1_Cu); z.SetNetCode(net.GetNetCode())
    z.SetLocalClearance(k.FromMM(.15)); z.SetMinThickness(k.FromMM(.15))
    z.SetThermalReliefGap(k.FromMM(.25)); z.SetThermalReliefSpokeWidth(k.FromMM(.25))
    poly=z.Outline(); poly.NewOutline()
    for x,y in ((30.3,30.3),(133.7,30.3),(133.7,101.7),(30.3,101.7)):
        poly.Append(k.FromMM(x),k.FromMM(y))
    board.Add(z)
    print("Zone outline created; building native connectivity",flush=True)
    board.BuildConnectivity()
    print("Filling ground zone",flush=True)
    filler=k.ZONE_FILLER(board)
    filler.Fill(board.Zones())
    assert z.IsFilled(), "native ground zone not filled"
    assert k.SaveBoard(str(a.candidate),board), "filled draft save failed"
    print("Saved filled candidate; native DRC still required",flush=True)

if __name__=="__main__":
    main()
