# Rev-A electrical source review

**DRAFT/HOLD. Native schematic/netlist checks are source evidence. PCB routing,
assembly and all physical qualification remain open.**

## Reference basis

The RP2350A has a dedicated QSPI I/O supply. APS6404L-SQN-SN is the 64 Mbit /
8 MiB, nominal 1.8 V part in SOP-8L(150). The candidate SOIC footprint has
3.9 x 4.9 mm nominal body dimensions and 1.27 mm pitch. Rev-A uses one local
nominal 1.8 V supply per paired RP QSPI_IOVDD and PSRAM VDD. Datasheet limits
do not establish a qualified board clock or footprint/assembly release.

A-MEM is the default source population. A-SAFE omits PSRAM but retains the
valid static QSPI rail. A-PG is an unimplemented future study: no alternate
regulator, source-select resistor or power-gate control exists in the present
schematic/BOM, and release tooling rejects that population.

## Per-tile architecture

1. External regulated 3V3 feeds RP IOVDD, ADC_AVDD, USB_OTP_VDD and VREG_VIN.
   VREG_AVDD receives the retained 33R RC filter. ADC_AVDD is connected to
   3V3 with decoupling; this source contains no separate ADC ferrite/filter.
2. The RP core buck uses the specified 3.3uH inductor and local decoupling.
   Compact switch-loop placement is a PCB requirement, not an achieved layout.
3. One AP2112K-1.8 per tile, U3/U13, is continuously enabled. Its output directly
   supplies local V1V8. No rail-select links or power-gated alternative exist.
4. Local V1V8 joins RP pin54 and PSRAM pin8. C19/C119 100nF and C20/C120 1uF
   are designated PSRAM decoupling; actual close placement remains pending.
5. Six native QMI signals join each RP directly to its PSRAM. The inherited
   MT-A0 switch/NAND and GPIO2/3 controls are removed. CE# has a local 1.8V
   pull-up; CLK/DQ startup pulldowns remain conservative candidates.
6. SWD/RUN has an independent five-pin header per RP. Bank0 interfaces use
   the common admitted 3V3 reference. GP0..3 and GP24..29 are reserved NCs.
7. Each RP owns its own memory and handles. This establishes logical failure
   containment; the shared 3V3 input, GND and board remain common physical
   failure domains.

## Layout contract

The planned four-layer allocation is L1 components/signals, L2 uninterrupted
GND, L3 power/slow control and L4 remaining signals. Place each PSRAM adjacent
to its RP QSPI pins and local rail capacitors; put buck components at the
regulator pins. Avoid reference-plane breaks and unnecessary QMI vias/stubs.
Record actual lengths and return paths after routing instead of claiming
matching from a floorplan.

The general candidate rule is 0.15/0.15mm track/space, 0.30mm drill with 0.60mm
via diameter and 0.30mm copper-to-routed-edge. Any local exception requires
a reviewed DRC rule and current supplier capability confirmation.

## Fabric contract

Each RP has two point-to-point worker ports on GP4..11 and GP12..19. The RP
owns worker SPI clock/CS/MOSI, REQ and STOP; S3 supplies MISO/READY/DONE.
The physical clock-master role is independent of logical memory-client
ownership. Native XML checks bind the physical RP and header pin numbers.

R401..R419 are required populated 0R source-series candidates for the implemented
worker/peer paths. DNP would open those paths. A 22-47R alternative requires
later measured tuning. The native QMI path has no added series switch.

R601..R622 provide candidate 47k bias: worker CS high, REQ/READY/STOP/DONE
low, peer CLK and READY low. These are passive idle biases, not isolation
from an unpowered S3. The peer clock belongs to M0 and peer READY to M1;
each RP owns its TX wire. Firmware enforces direction ownership after arm.

## Test access and startup

The measurement plan names actual schematic nodes for 3V3/GND, core 1V1,
local 1V8, RUN/SWCLK/SWDIO, QMI CS/CLK/DQ and interface handshakes. Dedicated
PCB test pads and connector footprints remain unimplemented placement work.
QMI test access must keep stubs short and provide an adjacent return.

The QMI diagnostic is SRAM/SWD-loaded and starts unarmed. A static supply
does not erase ROM-era pad behaviour. The first article must verify rails,
reset sequencing and bus idle levels before memory commands.

## Explicit non-closures

Native ERC and semantic checks cannot establish assembled rail stability,
startup safety, signal integrity, clock/throughput, temperature/current,
physical fault isolation, S3 interoperability, cordwood Z-clearance, PCB DRC,
manufacturing yield or order-time component stock. A-PG requires a future
design before those physical questions even apply.

See [the source correction record](../../../docs/dual-rp2350-compute-renaissance-001/HARDWARE-SOURCE-CONVERGENCE.md),
[the electrical freeze](REV-A-ELECTRICAL-FREEZE.md) and
[schematic status](kicad/SCHEMATIC-STATUS.md) for source evidence and remaining
release gates.
