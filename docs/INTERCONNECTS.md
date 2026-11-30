# Interconnect engineering and performance model

All numbers below are raw signalling ceilings or illustrative estimates, **not ESPluster measurements**. MB/s and kB/s are decimal; KiB is 1024 bytes. State directionality and overhead in every reported result.

## 1. Transport matrix

| Interface | Raw / illustrative payload | CPU considerations | Signals excluding GND/power | Best use / limits |
|---|---|---|---|---|
| Standard SPI | 10–40 MHz = 1.25–5 MB/s per direction; 60 MHz documented slave ceiling = 7.5 MB/s | queued DMA for bulk; interrupts and prep per transfer | 4 + READY | main data plane; master-owned, CS per device |
| Dual SPI HD | 40 MHz = 10 MB/s data phase, one direction | hardware HD commands/DMA may reduce CPU | 2 data + CLK/CS + READY | research, command/turnaround overhead |
| Quad SPI HD | 40 MHz = 20 MB/s data phase, one direction | DMA, protocol-specific | 4 data + CLK/CS + READY | private bulk research; not full duplex |
| UART | 1–5 Mbaud; 8N1 0.1–0.5 MB/s each way before framing | FIFO/interrupt or supported UHCI DMA; shared HW with Bluetooth on some chips | 2 | simple point-to-point, chain/ring |
| I2S std/TDM | 48 kHz stereo 32-bit = 384 kB/s per direction; other frame rates below | circular DMA; buffer deadlines | BCLK, WS, TX, RX (+ optional MCLK) | stream/DSP; no native packet addressing |
| I2C | 400 kbit/s, 44.4 kB/s theoretical data-only after ACK bits; practical lower | ISR/FIFO and byte framing | 2 | management; open drain, pullups/capacitance |
| Classical CAN/TWAI | 1 Mbit/s raw, typical payload lower than 0.125 MB/s (8 byte frames) | hardware arbitration/CRC/retry | 2 differential, transceiver per node | long/noisy control fabric |
| RS-485 | e.g. 1–5 Mbaud with suitable transceivers, 0.1–0.5 MB/s 8N1 raw payload | UART service and half-duplex DE control; own protocol | 2 differential, transceiver | inter-brick cable, termination/bias |
| USB FS | 12 Mbit/s raw shared; application goodput must measure | host/device stack, buffering, scheduling | differential pair | PC/gateway; S3 host/device; C3 fixed Serial/JTAG |
| S3 LCD/CAM | 8-bit at 20 MHz = 20 MB/s data phase | DMA but custom clock/framing | 8 data + clock/control | experimental one-way link, large GPIO use |
| C6 SDIO/PARLIO | configuration-dependent, no baseline rate claim | DMA and controller-specific | implementation-specific | experimental, not replacement assumed |
| Wi-Fi/ESP-NOW/BLE | link-, channel-, payload- and retry-dependent | radio task, shared airtime, copies | none | CYD/gateway, wireless baseline, inter-brick |

For SPI use conservative initial 5 MHz, then 10, 20, 40 and 60 MHz only if supported by exact driver/target and electrical margins. Global target 10–20 MHz and private target 20–40 MHz after qualification. 60 MHz is not a guarantee or minimum. Standard SPI is full duplex electrically, but useful traffic may be asymmetric or idle. Half-duplex slave mode defines hardware commands, address/dummy/data phases and direction changes. Qualify supported host ID, driver, supported lane width and DMA modes; do not assume SPI3 HD or arbitrary QSPI compatibility until demonstrated. Do not connect unverified multi-driver quad rails. Memory SPI0/1 is not free application interconnect. Start FD.

I2S private links: BCLK = sample_rate * slots * bits_per_slot. For two 32-bit slots at 48 kHz: 3.072 Mbit/s and 384 kB/s per direction. Four 32-bit slots at 96 kHz: 12.288 Mbit/s / 1.536 MB/s; at 192 kHz: 24.576 Mbit/s / 3.072 MB/s. These higher TDM rates are experiments, not guaranteed peripheral combinations. Full duplex shares clocks and uses separate data lines. In a pipeline one clock source drives BCLK/WS and each stage has its own output segment. MCLK, if needed, needs additional routing. For generic data reserve synchronization words/sequence/CRC; absent payload transmit idle frames and account for wasted bandwidth. DMA ring overruns and underflows are faults. UART chain with two controllers per interior node; C3 two, S3 three (reserve console if needed). CAN external transceiver, termination at physical ends, classical 8-byte payload, no assumption of CAN-FD. RS-485 requires driver direction control and collision policy. USB-C connector presence alone says nothing about OTG or power path. CYD original ESP32 lacks native USB OTG; often a USB-UART bridge.

## 2. SPI timing and throughput

For single-lane SPI clock f Hz and B total bytes per slot, wire time is 8B/f seconds. With serialized fixed service/gap g seconds, effective wire bytes/s in one direction = B/(8B/f + g). Useful payload rate is P/(8B/f + g) with P <= B; count headers, padding, CRC, empty slots, retries and scheduling. Both directions may be useful but report them separately and sum only explicitly. For W lanes in HD data phase, raw byte rate W*f/8, then account for non-data phases.

Example: 20 MHz, g=25 us (illustrative gap, not measured) and no frame overhead:
| Slot size | Wire time | Approx one-direction rate |
|---:|---:|---:|
| 64 B | 25.6 us | 1.26 MB/s |
| 256 B | 102.4 us | 2.01 MB/s |
| 1024 B | 409.6 us | 2.36 MB/s |
| 4096 B | 1638.4 us | 2.46 MB/s |

Espressif S3 driver reports ~2 us descriptor setup and representative one-byte transaction times around 9–26 us depending on mode. They are not CPU time per byte and are not an ESPluster result. Queuing/pipelining can overlap CPU and wire time. Measure CPU separately: service cycles per transaction divided by core frequency gives CPU service time; for R completed transactions/s and C service cycles/transaction, one-core utilisation = R*C/f_cpu, plus application framing/copies/CRC and scheduling. Use per-core counters or RTOS run time with instrumentation overhead characterized; report combined and per-core CPU occupancy. Example R=2000, C=2400 cycles at 240 MHz uses 2% of one core before additional costs. Polling spin time counts even if no data moved; measure idle baseline. Use bounded DMA-compatible pools and avoid per-message allocation. Benchmark transfer block sizes 64/256/1024/4096/16384 where supported; segment when driver limit or latency requires it.

## 3. Topology bandwidth model

Eight workers with separate coordinator, global 20 MHz, private 40 MHz:
- Global bus: 2.5 MB/s each way aggregate over all workers (0.3125 MB/s per worker if equally shared); 5 MB/s aggregate bidirectional ceiling.
- Four private links: 5 MB/s per direction each; 40 MB/s aggregate bidirectional across all four.
- Combined raw link capacity 45 MB/s if all links simultaneously busy in both directions. Not end-to-end or application throughput.
- Pure eight-node chain (coordinator included in eight, seven edges) at 40 MHz: 70 MB/s summed bidirectional links. For eight workers plus coordinator, eight edges would be 80 MB/s; label node-count convention. This extra aggregate capacity helps local traffic, not distant routing.
- At 20 MHz, 4 KiB wire time 1.6384 ms per hop. Seven store-and-forward hops ≈11.47 ms before service overhead. Direct coordinator-to-worker one hop ≈1.64 ms; worker-to-worker via coordinator two ≈3.28 ms, plus service. Pipelining improves sustained throughput but not free routing.
- P1 pair-leader attachment has the same one global bus limit, fewer loads and selects, but two hops to a satellite. Global-to-private bridging consumes a leader's buffers and CPU.

Bandwidth is not additive across a route. Compute speedup = single-node completion time / cluster completion time on identical work; efficiency = speedup / number of worker nodes (also report cores and coordinator consumption). Model ideal job duration as input+dispatch+local compute+result+reduction; communication and serial work bound speedup. Use local intermediate data and send compact reductions. Measure useful task throughput, deadline misses, energy/job and hottest-node temperature, not just link speed.

## 4. Alternatives and trade-offs

I2C independent management starts at 100 kHz, progresses to 400 kHz only if measured rise time/loading allows. One set of correctly sized pullups, not all modules' pullups in parallel; total bus capacitance and sink capability decide. CAN and RS-485 can use straight differential cable/rails but need transceivers and appropriate physical-layer design. UART point-to-point is the cheapest fallback; no tied push-pull TX outputs. Half-duplex single-wire requires proper direction control/tri-state and collision policy; not default. For wireless, compare same job framing over Wi-Fi UDP/TCP or ESP-NOW, record channel, encryption mode, retry and loss, and don't equate PHY rate to payload. Use authenticated/encrypted management and paired gateways if exposed outside trusted bench.

See [protocol](PROTOCOL.md) for slot and flow-control design and [qualification](QUALIFICATION.md) for experiments.
