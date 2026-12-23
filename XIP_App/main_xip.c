/**
  ******************************************************************************
  * @file           : main_xip.c
  * @brief          : Punto de entrada de la Aplicacion Colorimeter 2.0 ejecutando
  *                   directamente desde Flash externa QSPI XIP (0x90000000, 8 MB).
  * @details
  * - El Bootloader (0x08000000) ya configuro:
  *     * Reloj del sistema a 480 MHz (HSE 25 MHz -> PLL1 VOS0)
  *     * QUADSPI Bank 1 en Memory-Mapped XIP @ 60 MHz (W25Q64JV)
  *     * MPU Region 0 (4 GB background), Region 1 (0x90000000 XIP), Region 2 (0x30000000 DMA)
  *     * I-Cache y D-Cache L1 habilitadas + VTOR = 0x90000000
  * - Por ello main_xip.c NO llama SystemClock_Config(), MPU_Config() ni MX_QUADSPI_Init().
  ******************************************************************************
  */

#include "main.h"
#include "board_config.h"
#include "color_monitor.h"
#include "console_uart.h"
#include "dma.h"
#include "gpio.h"
#include "HMI_Manager.h"
#include "i2c.h"
#include "spi.h"
#include "storage_manager.h"
#include "usart.h"

static StorageManager_HandleTypeDef hStorage;
static HMI_Manager_HandleTypeDef    hHmi;
static ColorMonitor_HandleTypeDef   hColorMonitor;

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
    MX_USART1_UART_Init();

    Console_Init(&huart1);
    HAL_Delay(150U);

    Console_Printf("==================================================\r\n");
    Console_Printf("  STM32H750 Colorimeter 2.0 [XIP @ 0x90000000]    \r\n");
    Console_Printf("  SYSCLK: %lu MHz | I-Cache=%u | D-Cache=%u       \r\n",
                   (unsigned long)(SystemCoreClock / 1000000UL),
                   (unsigned int)((SCB->CCR & SCB_CCR_IC_Msk) != 0U),
                   (unsigned int)((SCB->CCR & SCB_CCR_DC_Msk) != 0U));
    Console_Printf("==================================================\r\n\r\n");

    (void)StorageManager_AttachXip(&hStorage, &g_boardStorageConfig);

    if (HMI_Manager_Init(&hHmi, &g_boardHmiConfig) == HMI_OK)
    {
        (void)HMI_Manager_RunSelfTest(&hHmi);
    }
    else
    {
        Console_Printf("XIP WARN: Display ST7796S no disponible.\r\n");
    }

    if (ColorMonitor_Init(&hColorMonitor, &g_boardColorConfig, &hStorage) != SENSOR_OK)
    {
        Console_Printf("XIP WARN: Sensor OPT4048 no disponible en I2C2.\r\n");
    }

    while (1)
    {
        uint16_t touchX = 0U;
        uint16_t touchY = 0U;
        bool isPressed  = false;

        if (HMI_Manager_GetTouch(&hHmi, &touchX, &touchY, &isPressed) == HMI_OK && isPressed)
        {
            (void)HMI_Manager_DrawTouchMarker(&hHmi, touchX, touchY, ST7796S_COLOR_CYAN);
        }

        if (ColorMonitor_Task(&hColorMonitor))
        {
            const ColorMonitor_DataTypeDef *pColor = ColorMonitor_GetData(&hColorMonitor);
            if (pColor != NULL)
            {
                (void)HMI_Manager_UpdateColorSwatch(&hHmi, pColor->r, pColor->g, pColor->b);
            }
        }

        HAL_Delay(20U);
    }
}

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    HMI_Manager_SPI_TxCpltCallback(&hHmi, hspi);
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    HMI_Manager_SPI_ErrorCallback(&hHmi, hspi);
}

void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}
