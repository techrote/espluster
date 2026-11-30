# F0-PG scope-only evaluator

**Do not load or energize a board until the R1–R5 fixture gates in the parent README are explicitly authorized and reviewed.** This is not the MT-A0 diagnostic; never interchange images. The safe-idle image keeps GP2 low and can report ADC. The experimental build only performs one bounded rail pulse; no QMI direct transactions, cache, mapped memory, reset commands or writes. Default J2 open, external inhibit independent. Output-disable + null function and pad isolation/no-pulls requested before rail enable; actual pad behavior with bank off remains HOLD. No flash/OTP.

Build from pinned SDK a1438dff1d38bd9c65dbd693f0e5db4b9ae91779 (2.2.0):
~~~sh
cmake -S hardware/rp2350/memtile/f0-pg/firmware -B build-pg -DPICO_NO_PICOTOOL=1 -DPG_EXPERIMENTAL=OFF
cmake --build build-pg
cmake -S hardware/rp2350/memtile/f0-pg/firmware -B build-pg-exp -DPICO_NO_PICOTOOL=1 -DPG_EXPERIMENTAL=ON
cmake --build build-pg-exp
~~~
No automatic loading. Confirm ELF executable sections in SRAM and actual SDK startup behavior; boot ROM can run before firmware. Scope all six QMI lines, V1V8, EN and reset; passive probes only. J5 pin2 inhibit open drain with verified current; pin3 passive scope sense only. If fixture not authorized or supply off operation unsupported, stop.

Console commands: STATUS, STOP, exact PULSE RAIL (only experimental). One attempt per firmware session; no retry. ADC nominal 3.3V reference raw band 2172–2296 (~1.75–1.85V), off threshold 124 (~0.1V). Calibrate and confirm physical rail with independent instrument; conservative band may reject valid parts. Ramp deadline 5ms including 1ms continuously sampled dwell; maximum 10ms requested pulse from enable, sample gap >500us trips on next poll, droop after dwell and high voltage abort, 20ms discharge check and lockout. ADC thresholds are diagnostic only, not hardware interlock or maximum fault duration; firmware cannot stop a hung CPU or guarantee pulse length. No UART printing while requested on or discharging. Do not halt/step while enabled. External inhibit and controlled shutdown with verified discharge before any intentional reset. Uncontrolled reset/brownout remains separate blocker.

Host tests:
~~~sh
python3 hardware/rp2350/memtile/f0-pg/tests/test_pg.py -v
~~~
A passing model indicates commanded-state behavior only. Record exact source SHA/binary hashes, rail/pin traces, current, calibration, reset type, environmental conditions and physical witness. Scope-only completion is NOT PSRAM readiness or pass. No memory access implemented at this stage.
