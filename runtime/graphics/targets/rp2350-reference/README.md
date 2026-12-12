# Stock RP2350 SRAM graphics reference — Draft/HOLD

This is a **Pico 2 / RP2350 Arm** build using Pico SDK 2.2.0 pinned to
`a1438dff1d38bd9c65dbd693f0e5db4b9ae91779`. It is a RAM-load ELF, not a
production flash image. It exposes the existing ESPL v0/RG01 resident service
over an explicit SWD mailbox. The bank is 65,536 bytes of internal SRAM.
It does not initialize external GPIO, USB, UART, PIO, DMA or custom memory.
It makes no claim about an RP2350/S3 bulk physical transport.

Build using a compatible `arm-none-eabi` compiler in PATH:

```text
cmake -S runtime/graphics/targets/rp2350-reference -B build/rp2350-reference -DPICO_SDK_PATH=<pinned-sdk> -DGFX_SOURCE_SHA=<40-digit-source-commit>
cmake --build build/rp2350-reference --parallel 4
```

Loading/running, SWD connection and reset are separate physical operations
requiring owner authorization and the shared DevRig/board lease. Nothing in the
cloud build authorizes them. The firmware begins idle. An operator with an
admitted board can inspect `gfx_rp_mailbox` through the ELF's debug symbols.
Write command arguments first, command second, and consecutive
`command_sequence` last. Read only when `snapshot_begin == snapshot_end`, both
even, and recheck the beginning after reading. The command result is 0 on
success, 1 on refusal. `reply_valid` identifies the command sequence producing
the most recent complete 1,024-byte response.

Commands: STATUS=1; ARM=2; EXCHANGE=3; STEP=4 (0–16 quanta); STOP=5;
BENCH=6 (32 reference and 32 candidate palette expansions of 4,096 pixels).
ARM requires key `0x47584631`, distinct nonzero 16-bit owner/bank IDs, fresh
nonzero 32-bit authority-issued client/bank epochs and a 1,000–600,000 ms bound.
One ARM attempt is allowed per boot. EXCHANGE consumes a whole existing ESPL
slot from `request` and commits its reply to `response`. No new wire protocol
or opcode allocation is introduced. Automatic job stepping is bounded per
iteration. Abort or expiry disarms/cancels the service; the SRAM remains owned
by the firmware until a separately authorized restart. There is no DMA loan.

Kernel microbenchmark order here is fixed and is an initial functional timing
probe only. The S3 finalist campaign alternates candidates and controls; a
proper RP performance comparison needs the same procedure before promotion.
