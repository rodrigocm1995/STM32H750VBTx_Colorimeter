/**
  ******************************************************************************
  * @file           : system_stm32h7xx_xip.c
  * @brief          : CMSIS SystemInit seguro para ejecucion XIP en QSPI (0x90000000).
  * @details
  * A diferencia del system_stm32h7xx.c por defecto de CubeMX, este archivo:
  * - NO reinicia RCC ni apaga PLL1 (ya configurado a 480 MHz por el Bootloader).
  * - NO toca QUADSPI (sirviendo activamente las instrucciones XIP desde 0x90000000).
  * - Fija SCB->VTOR = 0x90000000 para que todas las IRQs (SysTick, DMA1, SPI1)
  *   apunten a la tabla de vectores de la aplicacion en QSPI.
  ******************************************************************************
  */

#include "stm32h7xx.h"
#include <stdint.h>

#if !defined(HSE_VALUE)
  #define HSE_VALUE    ((uint32_t)25000000U)
#endif
#if !defined(CSI_VALUE)
  #define CSI_VALUE    ((uint32_t)4000000U)
#endif
#if !defined(HSI_VALUE)
  #define HSI_VALUE    ((uint32_t)64000000U)
#endif

#define XIP_APP_VECT_TAB_BASE   (0x90000000U)

uint32_t SystemCoreClock = 480000000UL;
uint32_t SystemD2Clock   = 240000000UL;
const uint8_t D1CorePrescTable[16] = {0, 0, 0, 0, 1, 2, 3, 4, 1, 2, 3, 4, 6, 7, 8, 9};

void ExitRun0Mode(void)
{
    /* PWR_LDO_SUPPLY y VOS0 ya configurados por el Bootloader antes del salto XIP */
}

void SystemInit(void)
{
    /* Habilitar FPU (CP10 y CP11 acceso completo) */
#if (__FPU_PRESENT == 1) && (__FPU_USED == 1)
    SCB->CPACR |= ((3UL << (10U * 2U)) | (3UL << (11U * 2U)));
#endif

    /* Mantener relojes a 480 MHz, caches L1, MPU y QUADSPI configurados por el Bootloader */
    SCB->VTOR = XIP_APP_VECT_TAB_BASE;
    __DSB();
    __ISB();
}

void SystemCoreClockUpdate(void)
{
    /* El Bootloader fija SYSCLK = 480 MHz (PLL1) y D2 HCLK = 240 MHz */
    SystemCoreClock = 480000000UL;
    SystemD2Clock   = 240000000UL;
}
