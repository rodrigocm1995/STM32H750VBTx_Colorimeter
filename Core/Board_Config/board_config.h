/**
  *******************************************************************************************
  * @file           : board_config.h
  * @brief          : Immutable Board-Level Hardware Configuration (FANKE FK750M1-VBT6 V1.1)
  *******************************************************************************************
  */

#ifndef BOARD_CONFIG_H_
#define BOARD_CONFIG_H_

#include "main.h"
#include "storage_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =======================================================================================
   MAPA DE SECTORES RESERVADOS EN FLASH EXTERNA W25Q64JV (8 MB: 0x000000 .. 0x7FFFFF)
   ======================================================================================= */
#define BOARD_QSPI_CALIB_SECTOR_ADDR      (0x007FE000U) /* Penultimo sector 4 KB: Calib W/K */
#define BOARD_QSPI_SELFTEST_SECTOR_ADDR   (0x007FF000U) /* Ultimo sector 4 KB: Self-Test    */

/* Declaraciones externas de configuracion inmutable en Flash (.rodata) */
extern const StorageManager_InitTypeDef g_boardStorageConfig;

#ifdef __cplusplus
}
#endif

#endif /* BOARD_CONFIG_H_ */
