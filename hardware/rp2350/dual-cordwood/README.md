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
- Exact cordwood mating geometry is intentionally not frozen until the owner's actual S3 SuperMini is measured. Rev-A PCB may not be released with guessed mating holes/header offsets. Electrical/layout work can proceed around a mechanical datum envelope.

Files are generated/checked rather than hand-edited where practical. Manufacturing outputs are never accepted solely because a file exists.
