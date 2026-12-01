# SWD transport-slot diagnostic

Draft/HOLD. Custom Rev-A electrical board only. SRAM ELF, no conventional flash
installation. This is not the Pico2 physical GPIO map. The diagnostic uses the
same real PIO/DMA driver but starts no transfer on boot; no USB/UART stdio or
automatic PSRAM probe.

Inspect cm_transport_mailbox magic0x434d5431/version1 through later supervised
SWD. Write parameters/TX bytes, command, then strictly next command_sequence.
Command1 ARM,2 one1024-byte TRANSFER,3 permanent terminal quarantine. Role0
worker0,1 worker1,2 T0 peer master,3 T1 peer slave. Nonzero external-authority
local/remote epochs are required. Start at requested100kHz; no rate is admitted.

For peer, stage and arm T1 first, queue its slot, then T0. Verify exact8192 data
clocks and the extra release ACK from TRANSPORT.md. RX is unavailable until
DMA/release ownership returns. Timeout never recycles an active descriptor.
Read source, request-rate divider result, counters and fault status. The raw
slot probe does not qualify ESPL or compute semantics; use the integrated
machine plus S3 client for that separate witness.
