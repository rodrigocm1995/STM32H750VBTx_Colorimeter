/**
  ******************************************************************************
  * @file           : boot_main.c
  * @brief          : Bootloader XIP en Flash interna (128 KB @ 0x08000000) para
  *                   STM32H750VBT6 (FANKE FK750M1-VBT6 V1.1).
  * @details
  * - Inicializa el MCU a 480 MHz (HSE 25 MHz -> PLL1 VOS0), QUADSPI @ 60 MHz y USART1.
  * - Ventana de 800 ms en USART1 para recibir actualizaciones CRC-32 ("QFLH").
  * - Activa Memory-Mapped XIP @ 0x90000000 + MPU Region 1 (8 MB Cacheable/Exec).
  * - Valida la tabla de vectores en 0x90000000, habilita I-Cache/D-Cache,
  *   reubica SCB->VTOR = 0x90000000 y salta limpiamente a la aplicacion XIP.
  ******************************************************************************
  */

#include "main.h"
#include "boot_qspi_uart.h"
#include "console_uart.h"
#include "gpio.h"
#include "quadspi.h"
#include "storage_manager.h"
#include "usart.h"
#include <stdbool.h>
#include <stdint.h>

#define BOOT_SYNC_WINDOW_MS      (800U)
#define BOOT_APP_BASE_ADDR       (W25Q64_MEMORY_MAPPED_BASE_ADDR) /* 0x90000000 */
#define BOOT_APP_MAX_ADDR        (W25Q64_MEMORY_MAPPED_BASE_ADDR + BOOT_XIP_MAX_APP_BYTES)

static StorageManager_HandleTypeDef s_hBootStorage;

static const StorageManager_InitTypeDef s_bootStorageConfig = {
    .pHqspi             = &hqspi,
    .selfTestSectorAddr = 0x007FF000U,
    .calibSectorAddr    = 0x007FE000U,
    .manageMpuRegion    = true
};

static void Boot_SystemClockConfig(void);
static void Boot_MpuConfig(void);

static bool Boot_IsValidVectorTable(uint32_t appSp, uint32_t appReset)
{
    bool spInDtcm = (appSp >= 0x20000000U && appSp <= 0x20020000U);
    bool spInAxi  = (appSp >= 0x24000000U && appSp <= 0x24080000U);
    bool spValid  = (spInDtcm || spInAxi) && ((appSp & 0x7U) == 0U);

    bool pcValid  = (appReset >= (BOOT_APP_BASE_ADDR + 1U)) &&
                    (appReset < BOOT_APP_MAX_ADDR) &&
                    ((appReset & 0x1U) == 1U);

    return (spValid && pcValid);
}

static void Boot_JumpToXipApp(uint32_t appSp, uint32_t appReset)
{
    Console_Printf("[BOOT] Saltando a App XIP @ 0x%08lX (SP=0x%08lX, Reset=0x%08lX)...\r\n\r\n",
                   (unsigned long)BOOT_APP_BASE_ADDR,
                   (unsigned long)appSp,
                   (unsigned long)appReset);

    /* Esperar a que termine de salir el ultimo caracter por USART1 */
    uint32_t t0 = HAL_GetTick();
    while (__HAL_UART_GET_FLAG(&huart1, UART_FLAG_TC) == RESET && (HAL_GetTick() - t0) < 50U)
    {
    }

    __disable_irq();

    /* Detener SysTick y limpiar cualquier interrupcion pendiente del Bootloader */
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;

    for (uint32_t i = 0U; i < 8U; i++)
    {
        NVIC->ICER[i] = 0xFFFFFFFFU;
        NVIC->ICPR[i] = 0xFFFFFFFFU;
    }

    /* Liberar USART1; conservar relojes a 480 MHz, MPU Region 1 y QUADSPI XIP intactos */
    (void)HAL_UART_DeInit(&huart1);

    /* Habilitar relojes RAM_D2 y MPU Region 2 (256 KB Non-Cacheable) ANTES de encender D-Cache */
    __HAL_RCC_D2SRAM1_CLK_ENABLE();
    __HAL_RCC_D2SRAM2_CLK_ENABLE();
    __HAL_RCC_D2SRAM3_CLK_ENABLE();

    MPU_Region_InitTypeDef mpuDma = {0};
    HAL_MPU_Disable();
    mpuDma.Enable           = MPU_REGION_ENABLE;
    mpuDma.Number           = MPU_REGION_NUMBER2;
    mpuDma.BaseAddress      = 0x30000000U;
    mpuDma.Size             = MPU_REGION_SIZE_256KB;
    mpuDma.SubRegionDisable = 0x00U;
    mpuDma.TypeExtField     = MPU_TEX_LEVEL1;
    mpuDma.AccessPermission = MPU_REGION_FULL_ACCESS;
    mpuDma.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    mpuDma.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    mpuDma.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    mpuDma.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;
    HAL_MPU_ConfigRegion(&mpuDma);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
    __DSB();
    __ISB();

    /* Habilitar I-Cache y D-Cache L1 del Cortex-M7 para ejecucion XIP a maxima velocidad */
    SCB_EnableICache();
    SCB_EnableDCache();

    /* Reubicar tabla de vectores hacia la Flash externa QSPI */
    SCB->VTOR = BOOT_APP_BASE_ADDR;
    __DSB();
    __ISB();

    /* Cargar Main Stack Pointer de la aplicacion y saltar a Reset_Handler */
    __set_MSP(appSp);
    ((void (*)(void))(uintptr_t)appReset)();

    while (1)
    {
    }
}

int main(void)
{
    Boot_MpuConfig();
    HAL_Init();
    Boot_SystemClockConfig();

    MX_GPIO_Init();
    MX_QUADSPI_Init();
    MX_USART1_UART_Init();

    Console_Init(&huart1);
    HAL_Delay(50U);

    Console_Printf("\r\n==================================================\r\n");
    Console_Printf("   STM32H750 Colorimeter 2.0 - QSPI XIP Bootloader\r\n");
    Console_Printf("==================================================\r\n");

    if (StorageManager_Init(&s_hBootStorage, &s_bootStorageConfig) != W25Q64_OK)
    {
        Console_Printf("[BOOT] ERROR FATAL: W25Q64JV QSPI no responde.\r\n");
        Error_Handler();
    }

    Console_Printf("[BOOT] Ventana UART (%u ms) para actualizador 'QFLH'...\r\n",
                   (unsigned int)BOOT_SYNC_WINDOW_MS);

    if (Boot_WaitForSync(&huart1, BOOT_SYNC_WINDOW_MS))
    {
        (void)Boot_RunUartUpdater(&huart1, &s_hBootStorage);
    }

    while (1)
    {
        if (StorageManager_EnterXip(&s_hBootStorage) == W25Q64_OK)
        {
            uint32_t appSp    = *(const volatile uint32_t *)(uintptr_t)(BOOT_APP_BASE_ADDR);
            uint32_t appReset = *(const volatile uint32_t *)(uintptr_t)(BOOT_APP_BASE_ADDR + 4U);

            if (Boot_IsValidVectorTable(appSp, appReset))
            {
                Boot_JumpToXipApp(appSp, appReset);
            }

            (void)StorageManager_ExitXip(&s_hBootStorage);
            Console_Printf("[BOOT] Sin App XIP valida en 0x%08lX (SP=0x%08lX, Reset=0x%08lX).\r\n",
                           (unsigned long)BOOT_APP_BASE_ADDR,
                           (unsigned long)appSp,
                           (unsigned long)appReset);
            Console_Printf("[BOOT] Graba la App por ST-LINK (.stldr) o ejecuta Tools/flash_qspi.py...\r\n");
        }

        /* Esperar indefinidamente en bloques de 5 s hasta recibir imagen UART 'QFLH' */
        while (!Boot_WaitForSync(&huart1, 5000U))
        {
        }
        (void)Boot_RunUartUpdater(&huart1, &s_hBootStorage);
    }
}

static void Boot_SystemClockConfig(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    RCC_OscInitStruct.HSEState       = RCC_HSE_ON;
    RCC_OscInitStruct.PLL.PLLState   = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLM       = 5;
    RCC_OscInitStruct.PLL.PLLN       = 192;
    RCC_OscInitStruct.PLL.PLLP       = 2;
    RCC_OscInitStruct.PLL.PLLQ       = 2;
    RCC_OscInitStruct.PLL.PLLR       = 4;
    RCC_OscInitStruct.PLL.PLLRGE     = RCC_PLL1VCIRANGE_2;
    RCC_OscInitStruct.PLL.PLLVCOSEL  = RCC_PLL1VCOWIDE;
    RCC_OscInitStruct.PLL.PLLFRACN   = 0;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
    {
        Error_Handler();
    }

    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                       RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2 |
                                       RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.SYSCLKDivider  = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_HCLK_DIV2;
    RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
    RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV2;

    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
    {
        Error_Handler();
    }
}

static void Boot_MpuConfig(void)
{
    MPU_Region_InitTypeDef MPU_InitStruct = {0};

    HAL_MPU_Disable();

    MPU_InitStruct.Enable           = MPU_REGION_ENABLE;
    MPU_InitStruct.Number           = MPU_REGION_NUMBER0;
    MPU_InitStruct.BaseAddress      = 0x0U;
    MPU_InitStruct.Size             = MPU_REGION_SIZE_4GB;
    MPU_InitStruct.SubRegionDisable = 0x87U;
    MPU_InitStruct.TypeExtField     = MPU_TEX_LEVEL0;
    MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
    MPU_InitStruct.DisableExec      = MPU_INSTRUCTION_ACCESS_DISABLE;
    MPU_InitStruct.IsShareable      = MPU_ACCESS_SHAREABLE;
    MPU_InitStruct.IsCacheable      = MPU_ACCESS_NOT_CACHEABLE;
    MPU_InitStruct.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;

    HAL_MPU_ConfigRegion(&MPU_InitStruct);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}
