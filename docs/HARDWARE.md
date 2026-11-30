# Hardware construction and electrical contract

**Not a released schematic or pinout.** SuperMini clone layouts vary. Inspect both sides, trace unknown circuits and confirm board labels before applying power. Do not permanently solder a stack from this document alone.

## 1. Physical construction

The owner reports tiny boards previously needed underclocking and a direct topside heatsink would obstruct buttons or approach the red ceramic antenna. The rear thermal-via array suggests a more promising heat path. Verify it is connected to the exposed package pad/ground network rather than assuming from appearance.

Stack identical boards in one orientation like a deck of cards, initially at 8–12 mm spacing if connector/thermal clearance permits. Use nonconductive spacers or a frame to carry mechanical loads; castellations and rigid copper wires are not structural fasteners. Keep individual USB ports and BOOT/RESET accessible and allow connector plug clearance, not just PCB height. Use removable two-board modules, then four-board subassemblies. A continuous 8-board soldered monolith is a serviceability risk. Prefer reversible harnesses for bring-up, and detachable rail sections between subassemblies.

```text
 side elevation (not to scale)
 antenna end    chip/via area     USB end
   [ANT]-----------[SoC]------------[USB]  S3 A
                    [insulator]====+       thermal finger
   [ANT]-----------[SoC]------------[USB]  S3 B
                    [insulator]====+       thermal finger
   [ANT]-----------[SoC]------------[USB]  S3 C
                    [insulator]====+
                                   |       copper spine to remote sink
 Antenna keepout remains clear     |
```

Place global CLK/MOSI/MISO and management/power rails along castellated edges away from antenna where possible; place private wires only between paired boards. Straight rigid 0.4–0.6 mm tinned copper is a trial signal material, 1–1.5 mm copper is a trial power rail, subject to measured ampacity/voltage drop and mechanical clearance. Insulate crossovers (enamelled wire or sleeving), use dedicated ground returns close to clock/data, and avoid uncovered conductor where it could short to thermal copper. Wire diameter is not a substitute for a good signal return. Protect against accidental shorts and handling damage.

## 2. Signal groups and GPIO budget

All logic 3.3 V; no 5 V data. Active-low CS. Define symbolic pins in board manifests, never assume silk labels equal GPIO numbers.

| Signal group | Wires / worker GPIO | Wiring |
|---|---|---|
| Global standard SPI | 4 | CLK/MOSI/MISO common (MISO through isolation); one individually selected CS per worker |
| Global READY | 1 | Individual return or selected/multiplexed input; not push-pull wired together |
| Private standard SPI | 4 | Point-to-point only; fixed even-master/odd-slave |
| Private READY | 1 | Slave to master, no shared output |
| Independent I2C | 2 | SDA/SCL open drain, common pullups to 3.3 V |
| Optional SYNC | 1 | One driver, receivers only |
| Power/ground | 0 GPIO | Proper rated rails and return paths |

Full P0 worker target = 12 GPIO (13 with SYNC). Two quad links with READY and management would need 16 GPIO, subject to host/driver support. Coordinator target with direct N selects/READY = 3+2N data/selection pins, plus management/debug; eight nodes need 19 before other functions. Hardware SPI2 has six CS and SPI3 three; manual CS or external selection logic is possible, but must not glitch or bypass transaction locking. A mux for READY must preserve mapping and settle before sampling. An address decoder with enable can reduce controller pin count (three address pins plus enable for eight endpoints); implement one-hot inactive-high outputs and disable before changing address; test reset defaults, propagation delay and decode faults. Local decode requires hardware, not just firmware address checking after a global CS assertion. For early tests use direct CS and READY.

### Board manifest template

For every physical variant record:
- Vendor listing/lot, chip and package marking, front/back photos, PCB revision, dimensions, pad spacing and component height.
- Flash/PSRAM detected size and bus mode; available internal DMA heap; regulator marking, schematic or traced power path; USB VBUS/5 V/3V3 relation; maximum verified supply conditions.
- Pad label, actual GPIO, exposed edge/rear location, boot/strap reservation, flash/PSRAM reservation, onboard LED/button/OLED use, USB/JTAG use, input/output capability, selected function.
- Ground/thermal pad continuity and component clearance; antenna type/location.
- ESP-IDF version, board manifest revision and exact SPI peripheral routing.
- Coordinator and each worker position map, pair role, unique ID, CS/READY mapping; validate no overlap at build time.

S3 caution: GPIO0/3/45/46 are straps; GPIO26–32 typically memory pins and GPIO33–37 can also be reserved by octal memory; GPIO19/20 are native USB. Consult vendor GPIO reference and actual board. Candidate SPI2 native signals (S3 CS0=10, CLK=12, MISO=13, MOSI=11) and C3 (10,6,2,7 respectively) are SoC mappings, not a wiring recommendation; C3 GPIO2 is a strap. Preserve boot/debug functions. GPIO matrix flexibility is useful but timing and pin restrictions remain. Verify C3 OLED wiring (resolution, address, controller, occupied pins) and CYD display/touch/SD assignments. Do not spend reserved pins to reach paper GPIO counts.

## 3. Shared bus isolation and timing

Single master per bus. Keep CS inactive during boot, reset and before firmware initialization using hardware defaults. Design a per-worker output-enable tri-state buffer on global MISO (e.g. suitable 3.3 V LVC single-gate tri-state buffer with partial power-down/Ioff verified in its datasheet). Active-low OE can follow active-low CS, with fail-safe gating/disable during power-off/reset. Use a defined pull state and verify OE timing, output leakage and voltage levels; exact circuit and part selection are qualification tasks. Avoid assuming an unselected ESP32 automatically releases MISO under every boot/fault/driver state. Do not use series resistors as contention protection. For initial multi-slave wiring, isolation is the baseline, not a post-failure optional tweak. Check MOSI/CLK input backfeed as well: coordinated power, Ioff-rated buffers or other verified isolation for independently unpowered nodes. Disable all selects before reset or reconfiguration. No hot-plug claim.

CLK and MOSI master-side source series footprints/test resistors, and MISO on each driving node, are useful. Start with 22–47 Ω trials if scope reveals ringing; choose from measured edge shape, not clock rate alone. Keep global rail short, branches minimal and adjacent ground returns; private 8–12 mm gaps should be easier to qualify. Scope nearest and farthest node at worst loading and both directions, using short ground probes. Assess setup/hold, threshold margin, duty cycle, skew, overshoot and ringing against actual datasheet limits. Test boot and reset while other nodes transfer. Do not exceed measured clean rate. Differential buses for longer external cables; USB needs proper differential routing, not improvised long bare wires.

## 4. Power distribution

Default trial uses a regulated, current-limited 5 V source to verified board 5 V inputs and a substantial dedicated ground rail. 3.3 V logic power comes from each local regulator initially. Measure idle/peak/steady current per board, inrush and worst simultaneous CPU+DMA+radio loads. Size supply using measured peaks, cable/rail loss and margin; no exact current capacity is claimed. Illustrative budget only: nine S3s at 0.25 A average and 0.5 A instantaneous each plus 0.1 A C3 = 2.35 A average, 4.6 A peak; add margin and verify actual board/supply, connectors and protection. A 5 V rail supplying 2.35 A is 11.75 W input, not all heat in the chip. Fuse or current-limit branches/modules and prevent reverse feeding.

A 5 V linear regulator dropping to 3.3 V dissipates approximately (5−3.3)*I; at 200 mA this is 0.34 W plus quiescent loss. Compare USB-powered and separately regulated 3.3 V only after tracing whether the board permits direct 3V3 supply without regulator/USB reverse feeding. Never parallel multiple regulator outputs blindly. Separate or isolate USB VBUS during shared-power programming (appropriate data-only cable or verified power mux); ground/common reference still required. Use local decoupling close to supply pins and bulk capacitance near brick entry; provision initial 100 nF and 10–47 µF per board if compatible with regulator and inrush, then measure. Avoid excessive capacitance on reset-sensitive rails. Test ripple, brownout and connector temperature. Provide a physical power disconnect.

## 5. Thermal design and RF

Rear vias conduct heat toward PCB ground copper. Espressif's S3 layout guidance calls for a dense ground via connection at exposed pad; actual clone implementation must be inspected. Use a narrow 2–3 mm copper comb/spine as a starting geometry, individual fingers beneath via region, electrically insulating thermally conductive pad or thin ceramic-filled adhesive. Flat clean contact, no crushing components, cover nearby bare pads safely, verify dielectric isolation with a meter both before and after clamping/cure. Never use conductive silver/graphite material in contact with exposed circuitry; even nonconductive thermal compounds may have finite dielectric strength. Epoxy is permanent and adds thermal resistance; first use removable pads/clamps. Do not rely on solder mask as the only insulation. Thermal copper initially floating, separate from signal ground/power; intentional bonding later only after electrical and RF tests. Avoid ground loops, contact with USB shells, and thermal expansion stress. Attach CPU/TO-220/laptop heatpipe or GPU cooler at remote spine end with independently supported mass; a giant cooler is unnecessary for one node, potentially useful for many. Provide airflow between boards and across regulators; remote fan may cool both, but avoid nearby antenna metal and motor noise.

Espressif's module design guidance uses ~15 mm antenna keepout when the antenna cannot protrude; this is a reference for module integration, not a measured keepout for ceramic-antenna SuperMini clones. No copper fingers, wire rails, fan housing or neighbouring powered antennas should be deliberately placed in the clearance region. Stacked antennas inherently couple and are shadowed; use one gateway mounted clear of the stack, wired workers radio-disabled by default. Measure RSSI, packet loss, throughput and orientations before/after heatsinking, at fixed channel/Tx power and test distance. Do not assume a grounded spine is an antenna improvement. Do not modify RF output power beyond legal and vendor limits.

Track chip internal temperature (use supported sensor API, not ambient), package surface, regulator, spine and ambient independently; use contact sensors, consistent emissivity for IR if available. Establish maximum safe temperature from the exact device and regulator specifications with margin, not a generic universal threshold. Test underclocked vs stock, radios off/on, no sink vs removable thermal comb vs forced air, 5 V vs verified 3.3 V input. Stop on unexpected heating, instability or electrical fault; don't deliberately overheat a board. Report steady state and gradients top/middle/bottom. No overclocking in baseline.

## 6. Practical BOM and assembly order

| Item | Initial two-board trial | Four/eight-worker brick |
|---|---|---|
| S3 boards | 2, same revision | N workers + coordinator |
| C3 OLED | optional | 1 per brick |
| Removable spacers/frame | 1 set | modular sections |
| Insulating thermal interface | 2 pads | N pads |
| Copper fingers/spine and remote cooler | trial piece | dimension after testing |
| Wire, insulated jumpers, GND returns | small set | rail plan per board |
| MISO buffers + CS default pulls | for shared-bus tests | each slave |
| Decoupling/series resistors | measured trials | verified values |
| 5 V regulated supply + branch protection | current-limited | sized from evidence |
| USB isolation/programming access | each board | serviceable |
| Logic analyser/scope, current and temperature instrumentation | if available | same |

Inventory → power one board → verify pin defaults → removable pair → confirm private SPI → protected shared bus with two targets → four workers → thermal/power/RF characterization → eight workers → permanent construction only after owner acceptance. Photograph both sides, record wiring continuity and revision. Any change to board batch, spacing, copper, pin routing, clock, power or buffer circuit may require requalification.

See [qualification](QUALIFICATION.md) and [references](REFERENCES.md).
