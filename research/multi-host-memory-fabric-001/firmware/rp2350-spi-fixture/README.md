# Passive PIO memory-command fixture (stage 1)
Separate Pico2 SRAM/SWD target, no flash or PSRAM emulation, no QMI configuration, no GPIO outputs. It observes fixed 32-bit mode-0 command/address from an independent synthetic source and records the last captured word and counters in debugger-visible SRAM. Pins GP2/3/4 are lab-only and explicitly NOT the production dual-tile pin map. Start at a slow manually controlled rate with long CS setup/release gaps; verify actual captures and aborts with an independent logic analyser. No live CYD flash-bus connection. The synthetic protocol has exactly 32 clocks per select; extra clocks are outside the specimen contract and are not counted/rejected by this PIO program. No assumption of uninterrupted real-time software polling; short/partial frames may time out or be missed. No memory-response path until this baseline is measured. Physical test NOT_RUN, target build pending.
```
cmake -S . -B build -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s -DPICO_NO_PICOTOOL=1
cmake --build build
```
Pinned SDK inherited from #18: a1438dff1d38bd9c65dbd693f0e5db4b9ae91779. No programming commands or physical activation supplied.
