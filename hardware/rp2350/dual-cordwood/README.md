# 2x2350Aw2xPSRAM-CORDWOOD Rev-A

**First-article engineering workspace.** Source of truth for the compact two-bank board. Draft/HOLD until all fabrication gates in docs/FABRICATION-READINESS.md close.

The board is two autonomous RP2350A memory processors, each owning one APS6404L 8MiB native-QMI bank. No AUX. Four S3 workers primary, two per bank; four per bank provisioned logically. Independent SWD/RUN, peer link and fabric headers. No coherent shared address space.

## Rev-A freeze decisions

- 4-layer FR-4, 1oz, ENIG candidate.
- RP2350A QFN-60 and APS6404L-SQN-SN SOP-8.
- Each QSPI/PSRAM domain supports mutually exclusive static 1.8V and experimental switched-1.8V population. **A-MEM static is the first assembled memory population.** A-PG is not the default.
- The static 1.8V source is not allowed to be simultaneously populated with the switched source path. Population checker rejects this.
- QMI stays local to each RP/PSRAM pair. Fabric is 3.3V bank-0 GPIO.
- No OTP, no automatic flash. Independent SWD/RUN mandatory.
- Rev-A-ELECTRICAL deliberately uses generic diagnostic fabric headers/test pads and does not directly mate the S3 SuperMini, so unknown row-to-row/Z geometry no longer blocks the electrical first article. Direct cordwood mating remains a later mechanical variant and will not use guessed coordinates.

Files are generated/checked rather than hand-edited where practical. Manufacturing outputs are never accepted solely because a file exists.
