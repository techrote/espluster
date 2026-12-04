# Dual-tile machine candidate

Draft/HOLD, flashless custom Rev-A SRAM/SWD target. Do not install this as a conventional Pico2 flash image.

The default CM_MACHINE_EXPERIMENTAL=OFF build rejects all arm requests and performs no worker transport or PSRAM probe. The ordinary ON build keeps CM_QMI_ISO005B_ENABLE OFF; a separate CI-only opt-in compiles the actual memory path but grants no electrical authority. The ON build still starts in safe idle and requires explicit debugger mailbox arm, admitted fixture/population and externally assigned nonzero bank/client epochs. No USB/UART stdio, OTP, rail switching or core1 launch is used.

Each RP owns one bank, two provisioned S3 clients, two PIO state machines and four DMA channels for worker links. Tile0 bank101 serves clients1/2; tile1 bank102 serves clients3/4. A 32KiB internal SRAM service is available for transport-first qualification; the QMI alternative admits only the destructively verified PSRAM prefix. The two clients share bounded foreground service quanta. Replies remain cached across idle polling; completed clients assert DONE. A stalled worker quarantines that port. An unresolved DMA buffer is never recycled.

The peer physical primitive has its own diagnostic ELF and model; cross-bank migration and partitioned workloads remain explicit host prototypes. This integrated target does not claim an automatic peer scheduler or coherent shared memory.

Build-only on this ISO005B branch: do not load or execute on hardware. Inspect the machine mailbox declaration in main.c for the exact field layout and keys. Write parameters before the next command sequence, then wait for acknowledgement. A STOP or transport ambiguity requires reset and fresh authority epochs. Neither a build nor an arm token establishes electrical admission.

ISO005B standard-grade only, new population key, hardware transaction completion witness and terminal bank quarantine. Prior direct-CS0 / ISO005-only instructions are superseded. No published response may be reused after a detected bank fault. See the 005B electrical HOLD report.
