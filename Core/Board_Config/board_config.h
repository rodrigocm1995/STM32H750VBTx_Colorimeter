/**
  *******************************************************************************************
  * @file           : board_config.h
  * @brief          : Immutable Board-Level Hardware Configuration (FANKE FK750M1-VBT6 V1.1)
  *******************************************************************************************
  */

#ifndef BOARD_CONFIG_H_
#define BOARD_CONFIG_H_

#include "main.h"
#include "color_monitor.h"
#include "HMI_Manager.h"
#include "storage_manager.h"
#include "ui_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =======================================================================================
   ATRIBUTO Y REGION DE MEMORIA DMA NON-CACHEABLE (RAM_D2: 0x30000000, 256 KB)
   ======================================================================================= */
#define BOARD_DMA_RAM_BASE_ADDR           (0x30000000U)
#define BOARD_DMA_BUFFER                  __attribute__((section(".dma_buffer"), aligned(32)))
#define BOARD_AXI_SRAM                    __attribute__((section(".axi_sram"), aligned(32)))

/* =======================================================================================
   MAPA DE SECTORES RESERVADOS EN FLASH EXTERNA W25Q64JV (8 MB: 0x000000 .. 0x7FFFFF)
   ======================================================================================= */
#define BOARD_QSPI_CALIB_SECTOR_ADDR      (0x007FE000U) /* Penultimo sector 4 KB: Calib W/K */
#define BOARD_QSPI_SELFTEST_SECTOR_ADDR   (0x007FF000U) /* Ultimo sector 4 KB: Self-Test    */

/* =======================================================================================
   CONSTANTES DE CONFIGURACION DEL SENSOR OPT4048 (BUS I2C2 DEDICADO: PB10/PB11)
   ======================================================================================= */
#define BOARD_OPT4048_I2C_ADDR            (OPT4048_ADDRESS_GND) /* 0x44 (7-bit canonica) */
#define BOARD_OPT4048_SAMPLE_MS           (200U)                /* Adquisicion a 5 Hz (4 x 50 ms) */
#define BOARD_OPT4048_WHITE_REF_Y         (3500.0f)             /* Respaldo 4x Nichia 519A */

#define BOARD_UI_REFRESH_PERIOD_MS        (50U)                 /* Periodo nominal de UI (reactivo a muestras) */
#define BOARD_UI_DEFAULT_BRIGHTNESS       (85U)                 /* Backlight PWM TIM3_CH4 al 85% */

/* =======================================================================================
   DECLARACIONES EXTERNAS DE CONFIGURACION INMUTABLE EN FLASH (.rodata)
   ======================================================================================= */
extern const StorageManager_InitTypeDef g_boardStorageConfig;
extern const ST7796S_InitTypeDef        g_boardLcdConfig;
extern const FT6336U_InitTypeDef        g_boardTouchConfig;
extern const HMI_Manager_InitTypeDef    g_boardHmiConfig;
extern const ColorMonitor_InitTypeDef   g_boardColorConfig;
extern const UIManager_InitTypeDef      g_boardUiConfig;

/* =======================================================================================
   INICIALIZACION DE MEMORIA DE PLACA (RELOJ RAM_D2 + MPU REGION 2)
   ======================================================================================= */
void Board_InitDmaMemory(void);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_CONFIG_H_ */
