# Portrait CYD + two SuperMinis · P4 CLEAR review
**Separate portrait review. Landscape R5 and portrait P2 are retained. Do not order before fit checks.**

This is a 100 × 100 mm, two-layer, 1.6 mm FR-4 open-frame carrier with seven windows with the
existing 10/2 mm double chamfers on the outside. The four spare windows each have 4 mm internal corner chamfers. The dual-USB CYD rotates 90 degrees
to stand in portrait. The SuperMinis flank the midpoint, with their USB
connectors facing the left and right exterior edges. CYD connectors face up
in the rear-view fit sheet. This revision centers the CYD plate; it does not
assume the unmeasured active-screen centering offset. The dashed outlines in
the 1:1 fit PDF identify the three module envelopes.

## SuperMini breakouts
The plated 2.54 mm rows immediately above and below each SuperMini carry
**every unused pin on its existing two main header rows**: 12 for A and 14
for B, including their separate local 3.3 V outputs. The already-used
cluster UART/5 V/ground positions are omitted from the breakout rows. No
under-board test/extension pads are assumed. A and B's 3.3 V rails remain
electrically separate; do not tie them together or feed an outside 3.3 V
source into the holes. Do not load the local 3.3 V more than the module's
regulator permits; no regulator spare-current budget has been verified.
See the breakout page in the PDF for the rear-view pin order.

## CN1 and optional accessory power
CN1 is general-purpose expansion, not an addressable LED controller or a
5 V LED output. GPIO27 is the first signal to verify for a small peripheral
or LED data. Some CYD revisions route GPIO22 on CN1; existing cluster UART
already uses GPIO22, so do not drive that line independently. CN1's 3.3 V
is not LED-strip power. Reference: [CYD schematic, CN1 area](
https://www.ardboard.com/downloads/ESP32_2432S028R_Schematics.pdf#page=2).

CN1's four face-to-face solder-access contacts are photo-estimated, like
P1/P3, and wired **only one-to-one** to the four 2.00 mm JC through-holes.
They are numbered bottom-to-top in this rear-view drawing; use the meter
to assign actual 3.3 V, ground, GPIO27 and the other pad. Do not infer
pin identities from this position numbering. The JC row is outside the CYD
outline and below SuperMini A. All seven original cutouts and all chamfers are unchanged. Its 1 mm drills and full 1.65 mm copper pads
clear both modeled host envelopes. The CN1 solder-access finger itself is
unchanged. Verify neighboring components, pin tails, and mechanical fit on
the actual boards before ordering. No socket removal is needed to measure
exposed tails.

- J2 AUX IN and J3 AUX OUT are separate 5.08 mm through-hole 5 V/GND pairs.
  They route directly to one another: the LED load returns to the external
  AUX supply, not through CN1, an S3, or the CYD regulator.
- **AUX +5 V is never joined to cluster +5 V.** LK6 is a removable
  **ground-only** link. Close it only when a data connection needs a common
  reference and there is no other ground bond. With LK6 open the two
  accessory rails have no on-board connection to the cluster rails.
- Use a regulated, current-limited 5 V source and fuse/size the field
  wiring for the actual load. Connector, joint and copper temperature
  have not been qualified. For long strips, feed their bulk power directly
  from the external supply rather than depending on this PCB.
- Use a suitable 3.3-to-5 V data buffer for a 5 V strip that requires it
  (for example, [an AHCT-family buffer](https://www.ti.com/product/SN74AHCT125)
  with power sequencing checked). Choose the verified GPIO27 position at
  JC. Keep data disabled when the accessory or buffer is unpowered to avoid
  powering it through the signal. No buffer or LED protocol is built in.

## P1/P3 direct overlap
The solder fingers rotate with the photographed CYD; they are not mirrored
onto arbitrary pads. The P1 finger comes from the upper edge. The P3 finger
comes in from the left. Each has four provisional plated solder-access holes
at 1.25 mm step / 0.50 mm drill. On the actual hardware verify the row pitch,
orientation, component clearance and registration from the four corner
mounts. P1 UART0 TX/RX and P3 GPIO21 are intentionally unconnected.
The frame bolts and spacers carry the load. Zero gap means the underside
of the carrier finger touches the CYD rear copper, not that both board tops
are flush. No direct joints or physical fit have been tested.

## Bring-up
Shared regulated 5 V at J1 and common ground. LK1, LK2 and LK3 are the
removable CYD, S3 A and S3 B power links. There is no connection between
3.3 V supplies. Keep all powered USB unplugged in shared-power mode.
For individual USB programming, unplug shared supply and remove all power
and UART links first. Restore the links only with power off.
- LK4 uses vertical shunts: CYD GPIO22 TX to A GPIO5 RX, A GPIO4 TX to CYD GPIO35 RX.
- LK5 uses horizontal shunts: A GPIO6 TX to B GPIO12 RX, B GPIO13 TX to A GPIO7 RX.
- C1 is an optional 100 µF/10 V (or higher), 2.5 mm radial part.
- Optional copper straps must parallel an existing net and never bypass LK1–LK3.
  Clear insulation over exposed spans is recommended.

Print the fit sheet at Actual Size and check its 50 mm bar. Check all four
CYD mounting holes, both solder finger rows, CYD USB plug access at the top
and the side-facing SuperMini USB plugs. In particular, the chosen S3 stance
puts their antennas toward the interior; verify actual antenna keepouts and
radio behavior next to the CYD. No Gerbers are included in this review.

## Independent review checklist

- Open the KiCad project and rerun DRC. The recorded run used KiCad 10.0.8 and reported zero violations and zero unconnected items; this is PCB-only, not schematic parity or physical qualification.
- Verify JC has four raw 2.00 mm pitch holes outside both the CYD and left SuperMini envelopes. The pad copper clears the modeled envelopes by at least 0.675 mm and 0.975 mm respectively. The CN1 direct-contact finger and all seven cutouts are unchanged from P3AUX.
- Print [the fit template and hookup guide](CYD-2xSuperMini-1to1-and-hookup.pdf) at Actual Size; check the 50 mm scale bar. Check the mounts, plug and antenna clearances, finger landing points and coplanarity on the actual fitted boards. The contact locations are estimates, not vendor dimensions.
- Meter P1 VIN/GND and the P3/CN1 pad identities on the actual CYD revision. Confirm the main 5 V links, separate accessory rails, UART direction, and test for USB backfeed before using USB and shared power together. First power-up: no USB, current-limited supply.
- Report CAD findings independently of bench results. No Gerbers or drill package are released here, and nothing has been ordered.
