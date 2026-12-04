# CYD memory diagnostic — Draft/HOLD, unbuilt initial source
Use ESP-IDF v5.4.2 matching the parent project. This project has no LCD/SD/touch/LED or fabric driver, no flash write tests, no GPIO toggling by app_main, no OTP operations. The default stock target disables PSRAM. Use a fresh build directory and sdkconfig for each configuration (avoid stale generated sdkconfig). 
```
idf.py -B build-stock -DSDKCONFIG=sdkconfig.stock set-target esp32
idf.py -B build-stock -DSDKCONFIG=sdkconfig.stock build
idf.py -B build-psram40 -DSDKCONFIG=sdkconfig.psram40.generated "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.psram40" set-target esp32
idf.py -B build-psram40 -DSDKCONFIG=sdkconfig.psram40.generated "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.psram40" build
```
The candidate PSRAM configuration initializes memory during IDF boot. **Do not flash it onto stock or unverified wiring.** Exact Kconfig symbols in v5.4.2, generated effective config, compiled image and PSRAM type compatibility must be verified. If no memory is found, report unavailable rather than fabricate a result. The stock build is intended to establish internal heap baseline. Flash commands intentionally omitted.
The test touches only owned allocation, not arbitrary physical addresses or the boot flash. A unique mixed index value (32-bit bijective mapping), complement, reverse verification and walking bits at sampled positions detect many data/address alias faults. Allocation sizes capped and timings exclude logging and task yields between chunks. Cache-hot/cold distinction not established. Percentiles are chunk read/write timing, not individual accesses or bus throughput. No claim of all physical capacity, full Himem, stress, DMA or application real-time reliability. All captures must be source and configuration bound independently.
