#!/usr/bin/env python3
from pathlib import Path
import re, sys
from check_structure import check
root=Path(__file__).resolve().parents[1]/"kicad"
required=["dual-cordwood.kicad_sch","m0.kicad_sch","m1.kicad_sch","fabric-connectors.kicad_sch","debug-recovery.kicad_sch","signal-conditioning.kicad_sch","peer-interconnect.kicad_sch","power-entry.kicad_sch","interface-idle-bias.kicad_sch"]
missing=[x for x in required if not (root/x).exists()]
if missing: raise SystemExit("missing schematic files: "+", ".join(missing))
alltext="\n".join((root/x).read_text() for x in required)
expect=["M0_W0_SCK","M0_W1_SCK","M1_W0_SCK","M1_W1_SCK","M0_PEER_TX","M1_PEER_TX","M0_PEER_CLK","M0_SWCLK","M1_SWCLK","M0_RUN","M1_RUN","V3V3","GND"]
bad=[x for x in expect if x not in alltext]
if bad: raise SystemExit("missing required nets: "+", ".join(bad))
for net in ["M0_W0_SCK","M0_W1_SCK","M1_W0_SCK","M1_W1_SCK","M0_W0_MOSI","M1_W1_MOSI"]:
    if net+"_PHY" not in alltext: raise SystemExit("missing conditioned physical net "+net+"_PHY")
refs=re.findall(r'property "Reference" "([^"]+)"',alltext)
for ref in ["J101","J102","J201","J202","J301","J302","J401","J501","C501","C502"]:
    if ref not in refs: raise SystemExit("missing reference "+ref)
print("schematic contract PASS:",len(required),"sheets,",len(expect),"required nets")

# Cross-sheet electrical contract: interface nets must be global labels, never merely local labels.
cross_sheet=["M0_W0_SCK","M0_W1_SCK","M1_W0_SCK","M1_W1_SCK","M0_PEER_TX","M1_PEER_TX","M0_PEER_CLK","M0_SWCLK","M1_SWCLK","M0_RUN","M1_RUN","V3V3","GND"]
for net in cross_sheet:
    if f'(global_label "{net}"' not in alltext:
        raise SystemExit("cross-sheet net is not global: "+net)
    if f'(label "{net}"' in alltext:
        raise SystemExit("cross-sheet net still has local-label instance: "+net)

# Basic KiCad S-expression structural sanity for hand-authored sheets.
def sexpr_balance(text):
    bal=0; quoted=False; esc=False
    for ch in text:
        if quoted:
            if esc: esc=False
            elif ch=="\\": esc=True
            elif ch=='"': quoted=False
            continue
        if ch=='"': quoted=True
        elif ch=="(": bal+=1
        elif ch==")": bal-=1
        if bal < 0: return bal
    return bal
for name in required:
    check(root/name)
    b=sexpr_balance((root/name).read_text())
    if b != 0: raise SystemExit(f"unbalanced KiCad S-expression {name}: {b}")

# Reserved/unimplemented GPIO must not masquerade as board-global interfaces.
for net in ["M0_ARM","M1_ARM","M0_UART_TX","M0_UART_RX","M1_UART_TX","M1_UART_RX","M0_GP26","M0_GP27","M0_GP28","M0_GP29","M1_GP26","M1_GP27","M1_GP28","M1_GP29"]:
    if f'(global_label "{net}"' in alltext:
        raise SystemExit("reserved tile-local net leaked global: "+net)
