/**
  *******************************************************************************************
  * @file           : storage_manager.c
  * @brief          : High-Level External QSPI Flash Storage Manager Implementation
  *******************************************************************************************
  */

#include "storage_manager.h"
#include "console_uart.h"
#include <stddef.h>
#include <string.h>

/* Self-test crosses two 256-byte page boundaries (16 B + 256 B + 28 B = 300 B) */
#define SM_SELFTEST_PAGE_OFFSET   (0x000000F0U)
#define SM_SELFTEST_DATA_LEN      (300U)

/* =======================================================================================
   INTERNAL HELPERS (CORTEX-M7 MPU REGION 1 GATING)
   ======================================================================================= */

static void Storage_SetQspiMpuAccess(StorageManager_HandleTypeDef *pMgr, bool enable)
{
    if (pMgr == NULL || pMgr->pInit == NULL || !pMgr->pInit->manageMpuRegion)
    {
        return;
    }

    MPU_Region_InitTypeDef mpu = {0};

    HAL_MPU_Disable();

    mpu.Enable           = enable ? MPU_REGION_ENABLE : MPU_REGION_DISABLE;
    mpu.Number           = MPU_REGION_NUMBER1;
    mpu.BaseAddress      = W25Q64_MEMORY_MAPPED_BASE_ADDR;
    mpu.Size             = MPU_REGION_SIZE_8MB;
    mpu.SubRegionDisable = 0x00U;
    mpu.TypeExtField     = MPU_TEX_LEVEL0;
    mpu.AccessPermission = MPU_REGION_FULL_ACCESS;
    mpu.DisableExec      = MPU_INSTRUCTION_ACCESS_ENABLE;
    mpu.IsShareable      = MPU_ACCESS_NOT_SHAREABLE;
    mpu.IsCacheable      = MPU_ACCESS_CACHEABLE;
    mpu.IsBufferable     = MPU_ACCESS_BUFFERABLE;

    HAL_MPU_ConfigRegion(&mpu);
    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
    __DSB();
    __ISB();

    pMgr->isMpuOpen = enable;
}

/* =======================================================================================
   PUBLIC API IMPLEMENTATION
   ======================================================================================= */

W25Q64_StatusTypeDef StorageManager_Init(StorageManager_HandleTypeDef *pMgr,
                                         const StorageManager_InitTypeDef *pInit)
{
    if (pMgr == NULL || pInit == NULL || pInit->pHqspi == NULL)
    {
        return W25Q64_ERR_PARAM;
    }

    memset(pMgr, 0, sizeof(*pMgr));
    pMgr->pInit = pInit;

    /* Ensure MPU Region 1 is closed while operating in Indirect mode (no speculative reads) */
    Storage_SetQspiMpuAccess(pMgr, false);

    Console_Printf("[STORAGE] Inicializando Winbond W25Q64JV sobre QUADSPI...\r\n");

    W25Q64_StatusTypeDef status = W25Q64_Init(&pMgr->hFlash, pInit->pHqspi);
    if (status != W25Q64_OK)
    {
        Console_Printf("[STORAGE] ERROR W25Q64_Init: %s (Cod: 0x%02X)\r\n",
                       W25Q64_GetStatusString(status), (unsigned int)status);
        return status;
    }

    pMgr->isReady = true;
    Console_Printf("[STORAGE] OK | JEDEC: 0x%06lX | UID: %02X%02X%02X%02X-%02X%02X%02X%02X | QE=%u\r\n",
                   (unsigned long)pMgr->hFlash.jedecId.rawId,
                   pMgr->hFlash.uniqueId[0], pMgr->hFlash.uniqueId[1],
                   pMgr->hFlash.uniqueId[2], pMgr->hFlash.uniqueId[3],
                   pMgr->hFlash.uniqueId[4], pMgr->hFlash.uniqueId[5],
                   pMgr->hFlash.uniqueId[6], pMgr->hFlash.uniqueId[7],
                   pMgr->hFlash.isQuadEnabled ? 1U : 0U);

    return W25Q64_OK;
}

W25Q64_StatusTypeDef StorageManager_AttachXip(StorageManager_HandleTypeDef *pMgr,
                                              const StorageManager_InitTypeDef *pInit)
{
    if (pMgr == NULL || pInit == NULL)
    {
        return W25Q64_ERR_PARAM;
    }

    memset(pMgr, 0, sizeof(*pMgr));
    pMgr->pInit                = pInit;
    pMgr->hFlash.pHqspi        = pInit->pHqspi;
    pMgr->hFlash.mode          = W25Q64_MODE_MEMORY_MAPPED;
    pMgr->hFlash.isInitialized = true;
    pMgr->hFlash.isQuadEnabled = true;
    pMgr->isReady              = true;
    pMgr->isMpuOpen            = true;

    Console_Printf("[STORAGE] Adjuntado en modo XIP activo (0x90000000, 8 MB via Bootloader)\r\n");
    return W25Q64_OK;
}

W25Q64_StatusTypeDef StorageManager_EnterXip(StorageManager_HandleTypeDef *pMgr)
{
    if (pMgr == NULL || !pMgr->isReady)
    {
        return W25Q64_ERR_STATE;
    }

    W25Q64_StatusTypeDef status = W25Q64_EnableMemoryMapped(&pMgr->hFlash);
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* Open MPU Region 1 only after QUADSPI peripheral is actively in Memory-Mapped mode */
    Storage_SetQspiMpuAccess(pMgr, true);
    return W25Q64_OK;
}

W25Q64_StatusTypeDef StorageManager_ExitXip(StorageManager_HandleTypeDef *pMgr)
{
    if (pMgr == NULL || !pMgr->isReady)
    {
        return W25Q64_ERR_STATE;
    }

    /* Close MPU Region 1 first to guarantee zero speculative reads before aborting XIP */
    Storage_SetQspiMpuAccess(pMgr, false);
    return W25Q64_AbortMemoryMapped(&pMgr->hFlash);
}

W25Q64_StatusTypeDef StorageManager_RunSelfTest(StorageManager_HandleTypeDef *pMgr)
{
    if (pMgr == NULL || !pMgr->isReady || pMgr->pInit == NULL)
    {
        return W25Q64_ERR_STATE;
    }

    const uint32_t sectorAddr = pMgr->pInit->selfTestSectorAddr & ~(W25Q64_SECTOR_SIZE_BYTES - 1U);
    const uint32_t writeAddr  = sectorAddr + SM_SELFTEST_PAGE_OFFSET;

    Console_Printf("\r\n--- StorageManager Self-Test (Sector 0x%06lX) ---\r\n",
                   (unsigned long)sectorAddr);

    /* 1. Borrado de sector de 4 KB + verificacion 0xFF */
    uint32_t t0 = HAL_GetTick();
    W25Q64_StatusTypeDef status = W25Q64_EraseSector4K(&pMgr->hFlash, sectorAddr);
    uint32_t eraseMs = HAL_GetTick() - t0;
    if (status != W25Q64_OK)
    {
        Console_Printf("[FAIL]  EraseSector4K: %s\r\n", W25Q64_GetStatusString(status));
        return status;
    }

    uint8_t txBuf[SM_SELFTEST_DATA_LEN];
    uint8_t rxBuf[SM_SELFTEST_DATA_LEN];
    memset(rxBuf, 0, sizeof(rxBuf));

    status = W25Q64_ReadQuad(&pMgr->hFlash, writeAddr, rxBuf, 16U);
    if (status != W25Q64_OK)
    {
        Console_Printf("[FAIL]  Blank-check ReadQuad: %s\r\n", W25Q64_GetStatusString(status));
        return status;
    }

    for (uint32_t i = 0U; i < 16U; i++)
    {
        if (rxBuf[i] != 0xFFU)
        {
            Console_Printf("[FAIL]  Blank-check: byte %lu = 0x%02X (esperado 0xFF)\r\n",
                           (unsigned long)i, rxBuf[i]);
            return W25Q64_ERR_COMM;
        }
    }
    Console_Printf("[OK]    Erase 4 KB @ 0x%06lX (%lu ms) | Blank check 0xFF\r\n",
                   (unsigned long)sectorAddr, (unsigned long)eraseMs);

    /* 2. Escritura Quad multipagina (300 B cruzando 2 fronteras de 256 B) */
    for (uint32_t i = 0U; i < SM_SELFTEST_DATA_LEN; i++)
    {
        txBuf[i] = (uint8_t)((i * 37U + 0xA5U) & 0xFFU);
    }

    t0 = HAL_GetTick();
    status = W25Q64_WriteData(&pMgr->hFlash, writeAddr, txBuf, sizeof(txBuf));
    uint32_t writeMs = HAL_GetTick() - t0;
    if (status != W25Q64_OK)
    {
        Console_Printf("[FAIL]  WriteData: %s\r\n", W25Q64_GetStatusString(status));
        return status;
    }
    Console_Printf("[OK]    Write Quad %u B @ 0x%06lX (%lu ms, 3 paginas)\r\n",
                   (unsigned int)sizeof(txBuf), (unsigned long)writeAddr, (unsigned long)writeMs);

    /* 3. Verificacion por lectura indirecta Fast Read Quad I/O (0xEB) */
    memset(rxBuf, 0, sizeof(rxBuf));
    status = W25Q64_ReadQuad(&pMgr->hFlash, writeAddr, rxBuf, sizeof(rxBuf));
    if (status != W25Q64_OK || memcmp(txBuf, rxBuf, sizeof(txBuf)) != 0)
    {
        Console_Printf("[FAIL]  Read Quad Indirecto (0xEB) no coincide\r\n");
        return (status != W25Q64_OK) ? status : W25Q64_ERR_COMM;
    }
    Console_Printf("[OK]    Read Quad Indirecto (0xEB): %u/%u bytes identicos\r\n",
                   (unsigned int)sizeof(txBuf), (unsigned int)sizeof(txBuf));

    /* 4. Entrada a Memory-Mapped XIP (0x90000000) + lectura directa por puntero CPU */
    status = StorageManager_EnterXip(pMgr);
    if (status != W25Q64_OK)
    {
        Console_Printf("[FAIL]  EnterXip: %s\r\n", W25Q64_GetStatusString(status));
        return status;
    }

    const volatile uint8_t *pXip =
        (const volatile uint8_t *)(W25Q64_MEMORY_MAPPED_BASE_ADDR + writeAddr);

    uint32_t xipErrors = 0U;
    for (uint32_t i = 0U; i < SM_SELFTEST_DATA_LEN; i++)
    {
        if (pXip[i] != txBuf[i])
        {
            xipErrors++;
        }
    }
    Console_Printf("[%s]    Memory-Mapped XIP @ 0x%08lX: %lu errores de %u B\r\n",
                   (xipErrors == 0U) ? "OK" : "FAIL",
                   (unsigned long)(W25Q64_MEMORY_MAPPED_BASE_ADDR + writeAddr),
                   (unsigned long)xipErrors,
                   (unsigned int)sizeof(txBuf));

    /* 5. Salida limpia XIP -> Indirecto + confirmacion JEDEC ID */
    status = StorageManager_ExitXip(pMgr);
    W25Q64_JedecIdTypeDef postId = {0};
    bool exitOk = (status == W25Q64_OK) &&
                  (W25Q64_ReadJedecId(&pMgr->hFlash, &postId) == W25Q64_OK) &&
                  (postId.rawId == W25Q64_JEDEC_ID_IQ || postId.rawId == W25Q64_JEDEC_ID_IM);

    Console_Printf("[%s]    Retorno XIP -> Indirecto | JEDEC post-XIP: 0x%06lX\r\n",
                   exitOk ? "OK" : "FAIL", (unsigned long)postId.rawId);
    Console_Printf("--------------------------------------------------\r\n\r\n");

    return (xipErrors == 0U && exitOk) ? W25Q64_OK : W25Q64_ERR_COMM;
}

W25Q64_StatusTypeDef StorageManager_ReadCalib(StorageManager_HandleTypeDef *pMgr,
                                              void *pBuf, uint32_t length)
{
    if (pMgr == NULL || !pMgr->isReady || pMgr->pInit == NULL ||
        pBuf == NULL || length == 0U || length > W25Q64_SECTOR_SIZE_BYTES)
    {
        return W25Q64_ERR_PARAM;
    }

    const uint32_t calibAddr = pMgr->pInit->calibSectorAddr & ~(W25Q64_SECTOR_SIZE_BYTES - 1U);
    if (pMgr->hFlash.mode == W25Q64_MODE_MEMORY_MAPPED)
    {
        memcpy(pBuf, (const void *)(uintptr_t)(W25Q64_MEMORY_MAPPED_BASE_ADDR + calibAddr), length);
        return W25Q64_OK;
    }

    return W25Q64_ReadQuad(&pMgr->hFlash, calibAddr, (uint8_t *)pBuf, length);
}

W25Q64_StatusTypeDef StorageManager_WriteCalib(StorageManager_HandleTypeDef *pMgr,
                                               const void *pData, uint32_t length)
{
    if (pMgr == NULL || !pMgr->isReady || pMgr->pInit == NULL ||
        pData == NULL || length == 0U || length > W25Q64_SECTOR_SIZE_BYTES)
    {
        return W25Q64_ERR_PARAM;
    }

    if (pMgr->hFlash.mode == W25Q64_MODE_MEMORY_MAPPED)
    {
        return W25Q64_ERR_STATE;
    }

    const uint32_t calibAddr = pMgr->pInit->calibSectorAddr & ~(W25Q64_SECTOR_SIZE_BYTES - 1U);
    W25Q64_StatusTypeDef status = W25Q64_EraseSector4K(&pMgr->hFlash, calibAddr);
    if (status != W25Q64_OK)
    {
        return status;
    }

    return W25Q64_WriteData(&pMgr->hFlash, calibAddr, (const uint8_t *)pData, length);
}

const W25Q64_HandleTypeDef *StorageManager_GetFlashHandle(const StorageManager_HandleTypeDef *pMgr)
{
    return (pMgr != NULL && pMgr->isReady) ? &pMgr->hFlash : NULL;
}
