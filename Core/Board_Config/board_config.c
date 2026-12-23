/**
  *******************************************************************************************
  * @file           : board_config.c
  * @brief          : Static Hardware Descriptors for STM32H750 Colorimeter 2.0 (FK750M1-VBT6)
  *******************************************************************************************
  */

#include "board_config.h"

extern QSPI_HandleTypeDef hqspi;
extern SPI_HandleTypeDef  hspi1;
extern I2C_HandleTypeDef  hi2c1;
extern I2C_HandleTypeDef  hi2c2;
extern TIM_HandleTypeDef  htim3;

/* =======================================================================================
   CONFIGURACION INMUTABLE DEL SUBSISTEMA DE ALMACENAMIENTO QSPI (.rodata)
   ======================================================================================= */
const StorageManager_InitTypeDef g_boardStorageConfig = {
    .pHqspi             = &hqspi,
    .selfTestSectorAddr = BOARD_QSPI_SELFTEST_SECTOR_ADDR,
    .calibSectorAddr    = BOARD_QSPI_CALIB_SECTOR_ADDR,
    .manageMpuRegion    = true
};

/* =======================================================================================
   CONFIGURACION INMUTABLE DEL DISPLAY TFT ST7796S (.rodata)
   SPI1 (PA5/PA6/PA7 @ 25 MHz, DMA1_Stream0) + Pines de control FK750M1-VBT6
   ======================================================================================= */
const ST7796S_InitTypeDef g_boardLcdConfig = {
    .pHSpi       = &hspi1,
    .pins        = {
        .csPort  = LCD_CS_GPIO_Port,   /* PC4 */
        .csPin   = LCD_CS_Pin,
        .dcPort  = LCD_DC_GPIO_Port,   /* PC5 */
        .dcPin   = LCD_DC_Pin,
        .rstPort = LCD_RST_GPIO_Port,  /* PB0 */
        .rstPin  = LCD_RST_Pin,
        .blPort  = LCD_BL_GPIO_Port,   /* PB1 (TIM3_CH4 PWM 1 kHz) */
        .blPin   = LCD_BL_Pin
    },
    .pHTimBl     = &htim3,
    .channelBl   = TIM_CHANNEL_4,      /* TIM3_CH4 en PB1 (AF2) */
    .width       = ST7796S_TFTWIDTH,
    .height      = ST7796S_TFTHEIGHT,
    .orientation = ST7796S_ORIENTATION_LANDSCAPE,
    .isIps       = true                /* Panel IPS Waveshare 3.5" requiere INVON */
};

/* =======================================================================================
   CONFIGURACION INMUTABLE DEL PANEL TACTIL FT6336U (.rodata)
   I2C1 (PB8=SCL, PB9=SDA @ 400 kHz) + TP_RST (PE7), direccion 7-bit 0x38
   ======================================================================================= */
const FT6336U_InitTypeDef g_boardTouchConfig = {
    .pHI2c      = &hi2c1,
    .devAddress = FT6336U_I2C_DEFAULT_ADDR,
    .pins       = {
        .rstPort = TP_RST_GPIO_Port,   /* PE7 */
        .rstPin  = TP_RST_Pin,
        .intPort = NULL,               /* Modo Polling */
        .intPin  = 0U
    }
};

const HMI_Manager_InitTypeDef g_boardHmiConfig = {
    .pLcdInit   = &g_boardLcdConfig,
    .pTouchInit = &g_boardTouchConfig
};

/* =======================================================================================
   CONFIGURACION INMUTABLE DEL SENSOR COLORIMETRICO OPT4048 (.rodata)
   I2C2 dedicado (PB10=SCL, PB11=SDA @ 100 kHz), direccion 7-bit 0x44
   ======================================================================================= */
const ColorMonitor_InitTypeDef g_boardColorConfig = {
    .hi2c           = &hi2c2,
    .devAddress     = BOARD_OPT4048_I2C_ADDR,
    .samplePeriodMs = BOARD_OPT4048_SAMPLE_MS,
    .range          = OPT4048_RANGE_AUTO,
    .convTime       = OPT4048_CONV_TIME_200_MS,
    .whiteRefY      = BOARD_OPT4048_WHITE_REF_Y
};

const UIManager_InitTypeDef g_boardUiConfig = {
    .pHmiConfig        = &g_boardHmiConfig,
    .refreshPeriodMs   = BOARD_UI_REFRESH_PERIOD_MS,
    .defaultBrightness = BOARD_UI_DEFAULT_BRIGHTNESS
};

/* =======================================================================================
   INICIALIZACION DE MEMORIA DMA EN DOMINIO D2 + CORTEX-M7 MPU REGION 2
   ======================================================================================= */
void Board_InitDmaMemory(void)
{
    /* 1. Habilitar relojes de SRAM1/2/3 en Dominio D2 (0x30000000, nativo para DMA1/DMA2) */
    __HAL_RCC_D2SRAM1_CLK_ENABLE();
    __HAL_RCC_D2SRAM2_CLK_ENABLE();
    __HAL_RCC_D2SRAM3_CLK_ENABLE();

    /* 2. Configurar MPU Region 2: 256 KB @ 0x30000000 como Normal Non-Cacheable (TEX=1, C=0, B=0) */
    MPU_Region_InitTypeDef mpu = {0};

    HAL_MPU_Disable();

    mpu.Enable           = MPU_REGION_ENABLE;
    mpu.Number           = MPU_REGION_NUMBER2;
    mpu.BaseAddress      = BOARD_DMA_RAM_BASE_ADDR;
    mpu.Size             = MPU_REGION_SIZE_256KB;
    mpu.SubRegionDisable = 0x00U;
    mpu.TypeExtField     = MPU_TEX_LEVEL1;
    mpu.AccessPermission = MPU_REGION_FULL_ACCESS;
    mpu.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    mpu.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    mpu.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    mpu.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&mpu);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
    __DSB();
    __ISB();
}
