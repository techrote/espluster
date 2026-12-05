#!/usr/bin/env python3
"""Derive first-stage stencil geometry; only remove paste from U2's eight lands."""
import argparse
from pathlib import Path
import pcbnew as k


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("source",type=Path)
    p.add_argument("dest",type=Path)
    a=p.parse_args()
    assert a.source.resolve()!=a.dest.resolve() and not a.dest.exists()
    board=k.LoadBoard(str(a.source))
    match=[f for f in board.GetFootprints() if f.GetReference()=="U2"]
    assert len(match)==1 and match[0].GetValue()=="APS6404L-SQN-SN"
    pads=list(match[0].Pads())
    assert {pad.GetNumber() for pad in pads}=={str(i) for i in range(1,9)}
    for pad in pads:
        assert pad.IsOnLayer(k.F_Paste) and pad.IsOnLayer(k.F_Cu) and pad.IsOnLayer(k.F_Mask)
        layers=pad.GetLayerSet()
        layers.RemoveLayer(k.F_Paste)
        pad.SetLayerSet(layers)
    if not k.SaveBoard(str(a.dest),board):
        raise RuntimeError("Could not save temporary dedicated stencil board")
    print("Removed F.Paste only from U2's 8 pads; copper and mask unchanged.")


if __name__=="__main__":
    main()
