/**
  *******************************************************************************************
  * @file           : board_config.c
  * @brief          : Static Hardware Descriptors for STM32H750 Colorimeter 2.0 (FK750M1-VBT6)
  *******************************************************************************************
  */

#include "board_config.h"

extern QSPI_HandleTypeDef hqspi;

const StorageManager_InitTypeDef g_boardStorageConfig = {
    .pHqspi             = &hqspi,
    .selfTestSectorAddr = BOARD_QSPI_SELFTEST_SECTOR_ADDR,
    .calibSectorAddr    = BOARD_QSPI_CALIB_SECTOR_ADDR,
    .manageMpuRegion    = true
};
