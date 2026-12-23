/**
  ******************************************************************************
  * @file           : Loader_Src.c
  * @brief          : STM32CubeProgrammer External Loader for Winbond W25Q64JV
  *                   on FANKE FK750M1-VBT6 V1.1 (STM32H750VBT6, QUADSPI Bank 1)
  ******************************************************************************
  * @details
  * Runs entirely from AXI SRAM (0x24000004) with interrupts disabled (pure polling).
  * Reuses the verified Core/W25Q64/w25q64_qspi.c driver and exact FK750M1 pins:
  *   PB6=BK1_NCS (AF10), PB2=CLK (AF9), PD11=IO0, PD12=IO1, PE2=IO2, PD13=IO3.
  ******************************************************************************
  */

#include "Dev_Inf.h"
#include "main.h"
#include "w25q64_qspi.h"
#include <stdint.h>

#define LOADER_OK    (1)
#define LOADER_FAIL  (0)

extern uint32_t _sbss;
extern uint32_t _ebss;
extern struct StorageInfo const StorageInfo;

static QSPI_HandleTypeDef   s_hqspi;
static W25Q64_HandleTypeDef s_hFlash;
static uint32_t             s_msTick = 0U;

/* ========================================================================== */
/* HAL OVERRIDES FOR POLLING-ONLY EXECUTION (SYSTICK POLLING, ZERO IRQS)      */
/* ========================================================================== */

HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    (void)TickPriority;
    /* 1 ms hardware tick at 64 MHz HSI using SysTick COUNTFLAG (no IRQ enabled) */
    SysTick->CTRL = 0U;
    SysTick->LOAD = 64000U - 1U;
    SysTick->VAL  = 0U;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    s_msTick      = 0U;
    return HAL_OK;
}

uint32_t HAL_GetTick(void)
{
    if ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) != 0U)
    {
        s_msTick++;
    }
    return s_msTick;
}

void HAL_Delay(uint32_t Delay)
{
    uint32_t start = HAL_GetTick();
    while ((HAL_GetTick() - start) < Delay)
    {
        __NOP();
    }
}

void Error_Handler(void)
{
    while (1)
    {
    }
}

/* ========================================================================== */
/* MINIMAL HARDWARE INIT (64 MHz HSI + VERIFIED FK750M1 QUADSPI PINS)         */
/* ========================================================================== */

static void Loader_InitQspiGpio(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_QSPI_CLK_ENABLE();

    /* PB6 -> QUADSPI_BK1_NCS (AF10) */
    gpio.Pin       = GPIO_PIN_6;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF10_QUADSPI;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* PB2 -> QUADSPI_CLK (AF9) */
    gpio.Pin       = GPIO_PIN_2;
    gpio.Alternate = GPIO_AF9_QUADSPI;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* PD11=IO0, PD12=IO1, PD13=IO3 (AF9) */
    gpio.Pin       = GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13;
    gpio.Alternate = GPIO_AF9_QUADSPI;
    HAL_GPIO_Init(GPIOD, &gpio);

    /* PE2=IO2 (AF9) */
    gpio.Pin       = GPIO_PIN_2;
    gpio.Alternate = GPIO_AF9_QUADSPI;
    HAL_GPIO_Init(GPIOE, &gpio);
}

static int Loader_InitQspiPeripheral(void)
{
    __HAL_RCC_QSPI_FORCE_RESET();
    __HAL_RCC_QSPI_RELEASE_RESET();

    Loader_InitQspiGpio();

    /* 64 MHz HSI / (1 + 1) = 32 MHz QSPI clock: 100% deterministic without PLL */
    s_hqspi.Instance                = QUADSPI;
    s_hqspi.Init.ClockPrescaler     = 1U;
    s_hqspi.Init.FifoThreshold      = 4U;
    s_hqspi.Init.SampleShifting     = QSPI_SAMPLE_SHIFTING_HALFCYCLE;
    s_hqspi.Init.FlashSize          = 22U; /* 2^(22+1) = 8 MB */
    s_hqspi.Init.ChipSelectHighTime = QSPI_CS_HIGH_TIME_4_CYCLE;
    s_hqspi.Init.ClockMode          = QSPI_CLOCK_MODE_0;
    s_hqspi.Init.FlashID            = QSPI_FLASH_ID_1;
    s_hqspi.Init.DualFlash          = QSPI_DUALFLASH_DISABLE;

    if (HAL_QSPI_Init(&s_hqspi) != HAL_OK)
    {
        return LOADER_FAIL;
    }

    if (W25Q64_Init(&s_hFlash, &s_hqspi) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    if (W25Q64_EnableMemoryMapped(&s_hFlash) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    return LOADER_OK;
}

static uint32_t Loader_Checksum(uint32_t startAddr, uint32_t size, uint32_t initVal)
{
    uint8_t  missalignSize = (uint8_t)(startAddr & 0x3U);
    uint32_t cnt;
    uint32_t val = initVal;

    startAddr -= missalignSize;
    size      += missalignSize;

    for (cnt = 0U; cnt < size; cnt += 4U)
    {
        uint32_t word = *(const volatile uint32_t *)(uintptr_t)(startAddr + cnt);
        if (cnt == 0U && missalignSize != 0U)
        {
            switch (missalignSize)
            {
                case 1U:
                    val += (word >> 8U)  & 0xFFU;
                    val += (word >> 16U) & 0xFFU;
                    val += (word >> 24U) & 0xFFU;
                    break;
                case 2U:
                    val += (word >> 16U) & 0xFFU;
                    val += (word >> 24U) & 0xFFU;
                    break;
                case 3U:
                    val += (word >> 24U) & 0xFFU;
                    break;
                default:
                    break;
            }
        }
        else if ((size - cnt) < 4U)
        {
            uint32_t rem = size - cnt;
            if (rem >= 1U) val += (word & 0xFFU);
            if (rem >= 2U) val += ((word >> 8U) & 0xFFU);
            if (rem >= 3U) val += ((word >> 16U) & 0xFFU);
        }
        else
        {
            val += (word & 0xFFU);
            val += ((word >> 8U)  & 0xFFU);
            val += ((word >> 16U) & 0xFFU);
            val += ((word >> 24U) & 0xFFU);
        }
    }

    return val;
}

/* ========================================================================== */
/* OFFICIAL STM32CUBEPROGRAMMER EXTERNAL LOADER ENTRY POINTS                  */
/* ========================================================================== */

int Init(void)
{
    /* Zero .bss manually (CubeProgrammer jumps directly to Init without startup.s) */
    for (uint32_t *p = &_sbss; p < &_ebss; p++)
    {
        *p = 0U;
    }

    __disable_irq();
    SystemInit();
    HAL_Init();

    return Loader_InitQspiPeripheral();
}

int Write(uint32_t Address, uint32_t Size, uint8_t *buffer)
{
    if (buffer == NULL || Size == 0U || Address < W25Q64_MEMORY_MAPPED_BASE_ADDR)
    {
        return LOADER_FAIL;
    }

    uint32_t offset = Address - W25Q64_MEMORY_MAPPED_BASE_ADDR;

    if (W25Q64_AbortMemoryMapped(&s_hFlash) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    W25Q64_StatusTypeDef st = W25Q64_WriteData(&s_hFlash, offset, buffer, Size);

    if (W25Q64_EnableMemoryMapped(&s_hFlash) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    return (st == W25Q64_OK) ? LOADER_OK : LOADER_FAIL;
}

int SectorErase(uint32_t EraseStartAddress, uint32_t EraseEndAddress)
{
    if (EraseStartAddress < W25Q64_MEMORY_MAPPED_BASE_ADDR ||
        EraseEndAddress < EraseStartAddress)
    {
        return LOADER_FAIL;
    }

    uint32_t startOffset = (EraseStartAddress - W25Q64_MEMORY_MAPPED_BASE_ADDR) &
                           ~(W25Q64_SECTOR_SIZE_BYTES - 1U);
    uint32_t endOffset   = EraseEndAddress - W25Q64_MEMORY_MAPPED_BASE_ADDR;

    if (W25Q64_AbortMemoryMapped(&s_hFlash) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    W25Q64_StatusTypeDef st = W25Q64_OK;
    while (startOffset <= endOffset && startOffset < W25Q64_FLASH_SIZE_BYTES)
    {
        /* Use 64 KB block erase when aligned and >= 64 KB span remains (10x faster) */
        if (((startOffset & (W25Q64_BLOCK_64K_SIZE_BYTES - 1U)) == 0U) &&
            ((endOffset - startOffset + 1U) >= W25Q64_BLOCK_64K_SIZE_BYTES))
        {
            st = W25Q64_EraseBlock64K(&s_hFlash, startOffset);
            startOffset += W25Q64_BLOCK_64K_SIZE_BYTES;
        }
        else
        {
            st = W25Q64_EraseSector4K(&s_hFlash, startOffset);
            startOffset += W25Q64_SECTOR_SIZE_BYTES;
        }

        if (st != W25Q64_OK)
        {
            break;
        }
    }

    if (W25Q64_EnableMemoryMapped(&s_hFlash) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    return (st == W25Q64_OK) ? LOADER_OK : LOADER_FAIL;
}

int MassErase(uint32_t Parallelism)
{
    (void)Parallelism;

    if (W25Q64_AbortMemoryMapped(&s_hFlash) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    /* Erase all 128 blocks of 64 KB (avoids single-timeout chip erase issues) */
    W25Q64_StatusTypeDef st = W25Q64_OK;
    for (uint32_t addr = 0U; addr < W25Q64_FLASH_SIZE_BYTES; addr += W25Q64_BLOCK_64K_SIZE_BYTES)
    {
        st = W25Q64_EraseBlock64K(&s_hFlash, addr);
        if (st != W25Q64_OK)
        {
            break;
        }
    }

    if (W25Q64_EnableMemoryMapped(&s_hFlash) != W25Q64_OK)
    {
        return LOADER_FAIL;
    }

    return (st == W25Q64_OK) ? LOADER_OK : LOADER_FAIL;
}

uint64_t Verify(uint32_t MemoryAddr, uint32_t RAMBufferAddr, uint32_t Size, uint32_t missalignement)
{
    uint32_t verifiedData = 0U;
    uint32_t initVal      = 0U;
    uint64_t checksum     = 0U;

    Size *= 4U;

    checksum = Loader_Checksum((uint32_t)(MemoryAddr + (missalignement & 0x0FU)),
                               Size - ((missalignement >> 16U) & 0x0FU),
                               initVal);

    while (Size > verifiedData)
    {
        if (*(const volatile uint8_t *)(uintptr_t)(MemoryAddr + verifiedData) !=
            *(const volatile uint8_t *)(uintptr_t)(RAMBufferAddr + verifiedData))
        {
            return ((checksum << 32U) + (MemoryAddr + verifiedData));
        }
        verifiedData++;
    }

    return (checksum << 32U);
}

/* Force linker to retain all external loader entry points and StorageInfo */
__attribute__((used))
int KeepInCompilation(void)
{
    (void)StorageInfo;
    return Init() + Write(0U, 0U, NULL) + SectorErase(0U, 0U) +
           MassErase(0U) + (int)Verify(0U, 0U, 0U, 0U);
}
