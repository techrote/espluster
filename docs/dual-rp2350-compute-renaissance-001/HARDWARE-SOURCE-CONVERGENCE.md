# A-MEM tile and debug source convergence

**Draft/HOLD. Source/netlist work only; no PCB layout, physical measurement,
manufacturing release or electrical qualification.**

## Reason for correction

PR #16 at 501ce8f34a75a1dc9f31a027c6c105bd82f009db froze direct native QMI with a
continuous 1.8 V QSPI_IOVDD/PSRAM domain. Its editable tile source still inherited
the MT-A0 bus switch, NAND and GPIO2/3 control. Both sheets reused references,
UUIDs and old project-instance paths. The debug sheet closed its root before
the placed headers and wires; native KiCad therefore omitted those objects.
A balanced-parentheses check passed this broken hierarchy.

The correction retains the existing substrate and implements its frozen
static A-MEM intent. The parent sheets have separate convergence work and
must pass native integration checks before any source-release claim.

## Exact source changes

| Item | Intake source | Corrected source |
|---|---|---|
| RP references | U1 duplicated in both tiles | U1, U11 |
| PSRAM references | U2 duplicated | U2, U12 |
| QSPI source | Each U5 continuously enabled AP2112K | U3, U13; same always-enabled circuit |
| QMI path | U3 CBTLV3245A between Q_* and M_* | Six direct local nets Q_CS/Q_CLK/Q_D0..3 |
| Gate logic | U4 LVC1G10 plus R9/R10/R11 | Removed, with its wires and labels |
| GPIO2/3 | QMI_ENABLE / ARM | Explicit unconnected reserved pins |
| Other unused pins | GP0/1/26..29 without NC markers; GP24/25 dangling management labels without headers | GP0/1/24..29 explicitly unconnected and reserved |
| CE pull-up | R3 memory-side and R13 RP-side | One R3/R103 pull-up to local 1.8 V |
| CLK/DQ bias | R4..R8 2.2k to GND | Retained as R4..R8 / R104..R108; physical effect unqualified |
| M1 passives | Duplicate R/C/L/Y references | R101 etc., C101 etc., L11, Y11 |
| RP cached pin names | M0/M1_SWCLK, SWDIO, RUN | Generic library names restored; board labels remain distinct |
| SWD model | Malformed modified generic connector | Local MemTile:SWD_HOST_1x05 with explicit external-host directions |
| SWD connections | Header objects ignored; reversed wire order | Headers inside one root; pins 1=3V3, 2=SWCLK, 3=SWDIO, 4=RUN, 5=GND |
| PSRAM local capacitors | C19/C20 both 100nF | C19/C119 100nF and C20/C120 1uF |
| Population metadata | Fictitious static/PG links and PG LDO | Actual static A-SAFE/A-MEM; A-PG explicitly unimplemented |
| Testpoint metadata | Implied named TP components | Exact schematic measurement nodes; PCB pads pending |

The 3.3 V input, RP core buck and VREG_AVDD filter, crystal, existing
decoupling, independent RUN pull-ups and PSRAM supply remain. The removed
switch/NAND's generic 3.3 V decoupling capacitors are retained as input
decoupling. Placement and exact component selections remain layout work.
No additional peer request pin is allocated. GP24/25 have no UART header and
firmware leaves them disabled, so their misleading management stubs are removed.
GP24..29 remain reserved.

Each tile file has a distinct UUID namespace and correct dual-cordwood
instance path under its actual parent sheet. Detached duplicate label legends
were removed. The local symbol library contains the explicit SWD-host symbol;
the generic connector library was not silently redefined to mask ERC.

The integrated engineering BOM now enumerates all 123 native components, including the 72 tile components, two debug headers, parent interfaces/power parts, 19 series resistors and 22 idle-bias resistors. Native XML comparison checks every reference and row quantity. It remains an engineering BOM: exact passive MPNs, connector footprints, placement and order-time sourcing are not released.
R101 now means M1's actual 33R VREG_AVDD filter, not the fictitious rail-select
link previously listed in design.json. A-PG has no populated row, source-select
resistor or implemented switched regulator in this source.

## Manufacturer constraints resolved

AP Memory APS6404L-SQN Rev4 page 5 specifies SN as SOP-8L(150), with nominal
3.90 mm body width, 4.90 mm body length and 1.27 mm pitch. The inherited
SOIC-8_3.9x4.9mm_P1.27mm candidate matches those nominal dimensions; the
components.csv description "208mil" was incorrect. Land-pattern tolerances,
courtyard and assembly orientation need actual PCB review.

Page 25 recommends low-ESR 1uF close to PSRAM VDD, optionally accompanied by
100nF. The source names that pair explicitly. Connectivity cannot prove
placement inductance or supply behaviour.

- [AP Memory Rev4 PDF, distributor-hosted manufacturer document](https://datasheet.lcsc.com/datasheet/pdf/e4837c3ece8a80ee971ed0b5568c89a7.pdf?productCode=C5360304)
- [AP Memory manufacturer download](https://www.apmemory.com/tw/downloadFiles/0324112120g3605268)

## Native evidence and regression

KiCad 9.0.2 exported the corrected tile/debug source. The intake baseline
reported 16 errors and 58 warnings. The intermediate tile-only correction
reduced that to 2 errors and 46 warnings, before the parent-sheet repair
made previously ignored objects visible. This historical intermediate count
is not the final whole-source ERC result; use the final exact CI artifact.
After the principal's parent-sheet corrections and removal of the unused
GP24/25 management stubs, native KiCad 9.0.2 on the integrated local hierarchy
reported zero violations. The A-MEM semantic check also passed that native XML.
Final remote CI must validate the same committed source. No ERC classes were
suppressed or severity rules changed by this correction.

The intermediate XML had 78 components and no duplicate references. Both
RP/PSRAM pairs and both SWD headers were present. All 12 dedicated QMI signals
directly connect their intended RP and PSRAM pins:

| Signal | RP pin | PSRAM pin |
|---|---:|---:|
| CS0 / CE# | 60 | 1 |
| CLK | 56 | 6 |
| DQ0 | 57 | 5 |
| DQ1 | 59 | 2 |
| DQ2 | 58 | 3 |
| DQ3 | 55 | 7 |

The shared-supply nodes are RP pin54, PSRAM pin8 and local AP2112 pin5, with
independent nets for the two tiles. AP2112 VIN/EN remain connected to 3.3 V.
Each debug header reaches its own RP SWCLK/SWDIO/RUN.

Run from the repository root:

    kicad-cli sch export netlist --format kicadxml --output /tmp/dual.xml \
      hardware/rp2350/dual-cordwood/kicad/dual-cordwood.kicad_sch
    python hardware/rp2350/dual-cordwood/tools/check_amem_netlist.py /tmp/dual.xml
    python hardware/rp2350/dual-cordwood/tools/check_design.py
    python hardware/rp2350/dual-cordwood/tools/preflight.py
    kicad-cli sch erc --format json --output /tmp/dual-erc.json \
      hardware/rp2350/dual-cordwood/kicad/dual-cordwood.kicad_sch

The checker consumes native XML and checks the tile/debug source roots,
UUID uniqueness, instance paths and deliberate unused pins. It rejects
shorted QMI signals, wrong memory pins, merged local rails, wrong SWD ordering,
duplicate references or surviving switch/gate topology. It neither changes
ERC severity nor substitutes for parent-sheet validation.

## First-article consequences

Use the corrected static A-MEM source for the SRAM/SWD QMI candidate. There is
no GPIO power switch or isolation switch to arm electrically; firmware arm
is a software admission boundary. The continuously powered domain and passive
bias must satisfy memory startup requirements before and during RP ROM
activity. Firmware loaded later through SWD cannot prove or undo earlier bus
activity.

Before fabrication, complete exact parts/footprints,
PCB layout/routing, DRC, connector access and measurement-pad placement.
Before memory commands, verify rails, resets, idle levels and debug control
on each actual RP independently. Establish integrity at the conservative
candidate configuration before changing frequency. An ID reply or a host
build is not a physical pass.

## Parent and interface correction

The principal repaired early root closes in power-entry, signal-conditioning and peer-interconnect. The power-entry capacitor/source definitions were outside `lib_symbols`; moving them into the cache made the actual power graph visible. Original series resistor symbols were rotated 90 degrees while their wires assumed vertical pins. The 19 resistor paths now connect their intended source and physical nets. Worker, peer and power-header wires were vertically reversed relative to library coordinates; native pin checks now enforce the published numbering. Local `DualCordwood` symbols preserve exact reviewed geometry without a generic-library mismatch.

The startup review found that firmware deliberately disables internal pulls and tests idle handshake levels before arming. The source had no external worker bias. A small completion adds R601–R622:47k CS pullups and REQ/READY/STOP/DONE pulldowns on four workers, plus peer CLK/READY pulldowns. STOP remains low in normal pre-arm state; a pullup would prevent the S3-first arm sequence. These are candidate electrical values, not measured qualification. They do not isolate an unpowered client or authorize unsafe sequencing.

The complete nine-sheet hierarchy exports123 components and passes unsuppressed local KiCad 9.0.2 ERC with 0 violations, both native semantic checks and complete engineering-BOM coverage. The legacy provisional-completion claim is replaced with this narrower evidence. No new peer pins, parallel bus, rail-switch experiment or PCB layout was introduced.
