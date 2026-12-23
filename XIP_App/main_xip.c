/**
  ******************************************************************************
  * @file           : main_xip.c
  * @brief          : Punto de entrada de la Aplicacion Colorimeter 2.0 ejecutando
  *                   directamente desde Flash externa QSPI XIP (0x90000000, 8 MB)
  *                   con LVGL v9.5.0 (doble buffer DMA), EEZ Studio y Pantone LUT.
  ******************************************************************************
  */

#include "main.h"
#include "board_config.h"
#include "color_monitor.h"
#include "console_uart.h"
#include "dma.h"
#include "gpio.h"
#include "i2c.h"
#include "lvgl_port.h"
#include "spi.h"
#include "storage_manager.h"
#include "tim.h"
#include "ui_manager.h"
#include "usart.h"

static StorageManager_HandleTypeDef hStorage;
static ColorMonitor_HandleTypeDef   hColorMonitor;
static UIManager_HandleTypeDef      hUi;

int main(void)
{
    /* Inicializar HAL (SysTick @ 1 kHz usando SystemCoreClock = 480 MHz) */
    HAL_Init();

    /* Rehabilitar interrupciones tras el salto limpio desde el Bootloader */
    __enable_irq();

    /* Inicializar perifericos de aplicacion (NO reiniciar QUADSPI ni reloj PLL1) */
    MX_GPIO_Init();
    MX_DMA_Init();
    MX_SPI1_Init();
    MX_I2C1_Init();
    MX_I2C2_Init();
    MX_TIM3_Init();
    MX_USART1_UART_Init();

    Console_Init(&huart1);
    HAL_Delay(150U);

    Console_Printf("==================================================\r\n");
    Console_Printf("  STM32H750 Colorimeter 2.0 [XIP @ 0x90000000]    \r\n");
    Console_Printf("  LVGL v9.5.0 + EEZ Studio + Pantone 3656 LUT     \r\n");
    Console_Printf("  SYSCLK: %lu MHz | I-Cache=%u | D-Cache=%u       \r\n",
                   (unsigned long)(SystemCoreClock / 1000000UL),
                   (unsigned int)((SCB->CCR & SCB_CCR_IC_Msk) != 0U),
                   (unsigned int)((SCB->CCR & SCB_CCR_DC_Msk) != 0U));
    Console_Printf("==================================================\r\n\r\n");

    (void)StorageManager_AttachXip(&hStorage, &g_boardStorageConfig);

    if (ColorMonitor_Init(&hColorMonitor, &g_boardColorConfig, &hStorage) != SENSOR_OK)
    {
        Console_Printf("XIP WARN: Sensor OPT4048 no disponible en I2C2.\r\n");
    }

    if (UIManager_Init(&hUi, &g_boardUiConfig) == SENSOR_OK)
    {
        (void)UIManager_AttachSensor(&hUi, &hColorMonitor);
    }
    else
    {
        Console_Printf("XIP WARN: Interfaz LVGL/EEZ no disponible.\r\n");
    }

    while (1)
    {
        (void)ColorMonitor_Task(&hColorMonitor);
        UIManager_Task(&hUi);
    }
}

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    HMI_Manager_SPI_TxCpltCallback(&hUi.hHmi, hspi);
    LVGL_Port_FlushComplete(hspi);
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    HMI_Manager_SPI_ErrorCallback(&hUi.hHmi, hspi);
    LVGL_Port_FlushComplete(hspi);
}

void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}
