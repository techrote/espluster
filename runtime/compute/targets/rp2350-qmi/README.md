# Rev-A-ISO005B CS1 transaction-interlock diagnostic

**ELECTRICAL HOLD. Build-only; no load, arm, fabrication or physical acceptance.**
The old direct-CS0 and ISO005-only topologies are incompatible. Native CS1 uses
inverted GP0 through the local 1.8 V inverter; QSPI CS0 is not connected. All
six memory paths are isolated outside the independent transaction window.
See hardware/rp2350/dual-cordwood/NATIVE-QMI-RESET-AND-TRANSACTION-INTERLOCK-005B.md.

Pico SDK a1438dff1d38bd9c65dbd693f0e5db4b9ae91779 is enforced. The safe and
ordinary experimental builds both keep CM_QMI_ISO005B_ENABLE OFF. Separate
CI-only opt-in compiles the actual interlock path with
CM_QMI_EXPERIMENTAL=ON and CM_QMI_ISO005B_ENABLE=ON; this is not authorization
to execute it on hardware. Legacy enable is refused. No flash, OTP, USB/UART
stdio, core1 or DMA to PSRAM. Only APS6404L-SQN-SN standard grade (not SQNX).
Read-only ROM CS1 size must be NONE before opt-in. 15 MHz mapped request;
direct ceiling 30 MHz. True measured QMI clocks and CE timings are NOT_RUN.
Firmware accesses the uncached alias using volatile byte loads/stores, and
requires the memory-side CE completion witness per transaction. Controller
bus expansion, bounded overhead and cutoff delay still require closure.
Legacy population key refused; ISO005B identity 0x49303542. Read the v3
diagnostic (84 bytes) through offline owner tooling. Faults are terminal and
require fresh authority epochs; never reuse an interrupted bank.

Physical instructions are deliberately withheld until I2/I4/I5/I7 electrical
gates close and the independent fixture and article are authorized. Do not
use old first-article procedures or force a fixture permit.
