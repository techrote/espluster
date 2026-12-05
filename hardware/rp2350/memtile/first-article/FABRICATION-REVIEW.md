# First-stage A0 fabrication review, not approval to order

- Outline is 43 × 58 mm. There are four copper layers: F.Cu, In1 ground,
  In2 3.3 V with low-speed crossovers, B.Cu. Confirm actual stackup with
  assembler. No controlled-impedance fabrication claim is made.
- Native drill report: 156 plated 0.30 mm vias plus 35 plated 1.00 mm header
  holes, 191 total and no NPTH. Eleven specific [via-in-pad locations](via-in-pad-review.csv)
  require fill and copper cap. Identify them in CAM with the assembler;
  do not substitute solder-mask tenting. These are not header pin holes.
- The review BOM/CPL fits 40 top-side parts, **leaves U2 absent**, and
  reserves J1–J4 and C20 for hand fit. C20 has two open copper/mask lands
  (1.525 × 1.60 mm, 0.65 mm gap), no paste apertures, and sits beside U2
  pin 8. Use one centered 0603, 0805 or 1206 low-ESR nominal 1 µF ceramic,
  checked for DC bias at 1.8 V. Fit C20 before powering a populated U2; do
  not treat the bypass as optional when U2 is fitted. The first-stage paste
  Gerber also omits all eight U2 apertures; its pads remain accessible.
  Confirm the actual stencil preview matches the DNP population. Do not
  fit the ARM shunt.
- Review all rotations in the actual assembly viewer, especially U1 exposed
  pad/paste, U3 pin 1, U4/U5 pin 1 and L1 tape dot. Absolute placement and
  Gerber coordinates use the same origin; the drill map lists the Y sign.
- Reference-only layout observations: LX has approximately 4.34 mm of top
  route with no layer change; the present XIN net has about 17.15 mm of
  board copper including its C1 branch. Inspect the clock loop/load and
  power returns against the Raspberry Pi reference; verify oscillator and
  power behavior before any PSRAM operation.
- No quote, slot, order, physical test, or permission to power is inferred
  from the review package. Check lot, allocation, DFM, and hold points
  in the [electrical review](../ELECTRICAL.md) first.
