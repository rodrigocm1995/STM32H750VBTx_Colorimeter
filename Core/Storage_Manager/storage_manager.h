/**
  *******************************************************************************************
  * @file           : storage_manager.h
  * @brief          : High-Level External QSPI Flash Storage Manager (W25Q64JV + Cortex-M7 MPU)
  *******************************************************************************************
  * @details
  * Architectural counterpart to Color_Monitor / HMI_Manager for external NOR Flash storage:
  * - Injects hardware configuration via immutable const StorageManager_InitTypeDef (from Board_Config).
  * - Encapsulates Cortex-M7 MPU Region 1 (0x90000000, 8 MB) dynamic gating so speculative reads
  *   are blocked in Indirect mode and full cached XIP access is enabled only in Memory-Mapped mode.
  * - Provides non-intrusive bring-up self-test (Erase 4 KB, Multi-Page Quad Write, Quad Read, XIP).
  *******************************************************************************************
  */

#ifndef STORAGE_MANAGER_H_
#define STORAGE_MANAGER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "main.h"
#include "w25q64_qspi.h"

/* =======================================================================================
   CONFIGURATION & HANDLE STRUCTURES (ST TAXONOMY)
   ======================================================================================= */

/**
  * @brief Immutable board-level initialization configuration for StorageManager (Flash .rodata).
  */
typedef struct
{
    QSPI_HandleTypeDef *pHqspi;            /* Injected HAL QSPI handle (e.g. &hqspi) */
    uint32_t            selfTestSectorAddr;/* 4 KB-aligned sector reserved for self-test */
    uint32_t            calibSectorAddr;   /* 4 KB-aligned sector reserved for W/K calibration */
    bool                manageMpuRegion;   /* True to dynamically gate MPU Region 1 (0x90000000) */
} StorageManager_InitTypeDef;

/**
  * @brief Runtime handle for StorageManager (Multi-instance, DI compliant).
  */
typedef struct
{
    const StorageManager_InitTypeDef *pInit;     /* Pointer to immutable board configuration */
    W25Q64_HandleTypeDef              hFlash;    /* Owned low-level W25Q64JV driver handle */
    bool                              isReady;   /* True once flash init & JEDEC ID pass */
    bool                              isMpuOpen; /* True while MPU Region 1 allows XIP access */
} StorageManager_HandleTypeDef;

/* =======================================================================================
   PUBLIC API PROTOTYPES
   ======================================================================================= */

W25Q64_StatusTypeDef        StorageManager_Init(StorageManager_HandleTypeDef *pMgr,
                                                const StorageManager_InitTypeDef *pInit);
W25Q64_StatusTypeDef        StorageManager_AttachXip(StorageManager_HandleTypeDef *pMgr,
                                                     const StorageManager_InitTypeDef *pInit);
W25Q64_StatusTypeDef        StorageManager_EnterXip(StorageManager_HandleTypeDef *pMgr);
W25Q64_StatusTypeDef        StorageManager_ExitXip(StorageManager_HandleTypeDef *pMgr);
W25Q64_StatusTypeDef        StorageManager_RunSelfTest(StorageManager_HandleTypeDef *pMgr);
W25Q64_StatusTypeDef        StorageManager_ReadCalib(StorageManager_HandleTypeDef *pMgr,
                                                     void *pBuf, uint32_t length);
W25Q64_StatusTypeDef        StorageManager_WriteCalib(StorageManager_HandleTypeDef *pMgr,
                                                      const void *pData, uint32_t length);
const W25Q64_HandleTypeDef *StorageManager_GetFlashHandle(const StorageManager_HandleTypeDef *pMgr);

#ifdef __cplusplus
}
#endif

#endif /* STORAGE_MANAGER_H_ */
