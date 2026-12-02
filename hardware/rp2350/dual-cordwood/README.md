# 2x2350Aw2xPSRAM-CORDWOOD Rev-A

**Draft/HOLD: corrected schematic source and executable firmware candidates. No PCB layout or physical qualification.** This programme continues PR #16 through [compute-machine PR #17](https://github.com/techrote/espluster/pull/17); it preserves MEMTILE, runtime and transport ancestry.

Each RP2350A owns one APS6404L and two diagnostic S3 ports. Persistent datasets stay in their owning bank; the other RP is reached by explicit messages. The preferred first machine is two independent stateful compute tiles. A narrow peer link supports experiments in coordination and explicit staged transfer. It does not create coherent shared memory.

## Actual source population

| Population | RP / static 1.8V | PSRAM | Status |
|---|---|---|---|
| A-SAFE | Both populated | U2/U12 DNP | Source variant for independent debug/transport bring-up |
| A-MEM | Both populated | U2/U12 populated | Default memory source variant |
| A-PG | No implemented circuit | No buildable population | Future study only; no switched regulator or selection links exist |

Each local 1.8V rail continuously supplies QSPI_IOVDD and its PSRAM. Six dedicated QMI signals connect directly; the inherited bus switch, NAND and GPIO2/3 control were removed to match the already-frozen A-MEM intent. There is no local boot NOR, OTP operation or autonomous flash image. The first target runs from SRAM through independent SWD/RUN access.

Four worker headers provide SCK, CS_N, MOSI, MISO, REQ, READY, STOP, DONE, 3V3 reference and GND in that order. RP is the wire clock owner even when S3 is the logical service client. The pin groups require the implemented PIO transport rather than copying a hardware-SPI pin assignment from another board.

The peer is fixed: M0 drives CLK, each RP drives its TX, and M1 alone drives READY. The diagnostic protocol uses an extra acknowledgement clock after the 1024-byte payload. GP0..3 and GP24..29 are reserved NCs; there is no phantom management UART or rail-control GPIO.

R401..R419 are populated 0-ohm source-series candidates; changing to 22–47ohms requires measured evidence. R601..R622 are 47k candidate idle biases: worker CS high; REQ/READY/STOP/DONE low; peer CLK/READY low. These supply defined pre-arm levels but provide no isolation from an unpowered S3. P0 must establish safe supply sequencing and common I/O reference.

## Source verification

Native KiCad 9.0.2 local export reports zero errors and zero warnings without exclusions. Dedicated XML checks verify direct QMI, separate rails, SWD, physical header pin numbers,19 series paths, 22 idle biases and all 123 engineering BOM references. The branch CI regenerates native evidence and binds it to the commit. See [schematic status](kicad/SCHEMATIC-STATUS.md) and [correction record](../../../docs/dual-rp2350-compute-renaissance-001/HARDWARE-SOURCE-CONVERGENCE.md).

The engineering BOM is complete by reference, but final passive MPNs, connector footprints, order-time sourcing and placement remain open. `testpoints.csv` lists measurement requirements; it does not claim that PCB pads exist. The4-layer stack and route budgets are requirements, not a routed board.

Generic diagnostic headers avoid guessing S3 cordwood mating geometry. Exact connector selection, accessible test pads, PCB placement/routing, DRC, assembly outputs and owner release remain fabrication gates. See [fabrication readiness](../../../docs/FABRICATION-READINESS.md) and the [first-article campaign](../../../docs/dual-rp2350-compute-renaissance-001/FIRST-ARTICLE.md).
