# Two-CYD replication: COM13 and COM14

The identical alignment firmware (source tag `b2acea7d4816f27052c1d9bce96a4de884d02a9e`, application SHA-256 `68b27f84764edd27cb28e2b26ec389840dda26a13cca72a5f9a1762793baf6eb`) ran on both units. USB identity and selected app slot were checked before the verified COM13 app-only write. COM14 was reset without a write for its repeat. Same 20 case settings per board; 80→40 MHz on COM13, 40→80 MHz on COM14.

**40/40 final LCD-memory checks exact** across 1,464 completed transfers and 3,072,000 pixel samples on two units. All three dispersed aligned row fixtures at both clocks read exact on both units in async and blocking modes. These tests use a final GRAM witness for each case, not optical timing or readback of every transferred frame.

| Matched case | COM13 completed transfers/s | COM14 |
| --- | ---: | ---: |
| 1% compact, 80 MHz, full | 20.6064 | 20.6064 |
| 1% compact, 80 MHz, aligned row | 22.2091 | 22.2091 |
| 1% compact, 40 MHz, full | 15.6158 | 15.6158 |
| 1% compact, 40 MHz, aligned row | 22.1211 | 22.1211 |
| 1% dispersed, 80 MHz, full | 20.3962 | 20.3962 |
| 1% dispersed, 80 MHz, aligned row | 8.7669 | 8.7669 |

Use full transfer where changes are broad or scattered. No product default or release was changed. Earlier 80 MHz errors were observed on COM14 before alignment; same unaligned negative controls were not rerun on COM13. [Original A/B and reverted-error evidence](../README.md) · [archive](evidence.zip) · [full CSV](results.csv) · [summary](summary.json). Archive 20,863 bytes, SHA-256 `58fa85ace625a85266edd7ff02d7385d3dd4231d9ea439b56749b83f7d508879`.
