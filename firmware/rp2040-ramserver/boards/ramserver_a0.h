#ifndef _BOARDS_RAMSERVER_A0_H
#define _BOARDS_RAMSERVER_A0_H
// pico_board_cmake_set(PICO_PLATFORM, rp2040)
// Candidate 1.8 V NOR, slow generic boot2. Not qualified for ROM or XIP at 1.8 V.
#define PICO_BOOT_STAGE2_CHOOSE_GENERIC_03H 1
#define PICO_FLASH_SPI_CLKDIV 8
#define PICO_FLASH_SIZE_BYTES (4 * 1024 * 1024)
#define PICO_XOSC_STARTUP_DELAY_MULTIPLIER 6
#endif
