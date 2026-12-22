/**
  *******************************************************************************************
  * @file           : w25q64_qspi.h
  * @brief          : Modular QUADSPI NOR Flash Driver for Winbond W25Q64JV (8 MB / 64 Mbit)
  *******************************************************************************************
  * @details
  * Designed for STM32H7xx QUADSPI peripheral (Bank 1, 4-line Quad I/O) following
  * STMicroelectronics naming taxonomy, Dependency Injection (DI), and defensive programming:
  * - Hardware-agnostic handle injection: receives QSPI_HandleTypeDef* in W25Q64_Init().
  * - Supports Software Reset, JEDEC ID verification (0xEF4017 / 0xEF7017), 64-bit Unique ID,
  *   Status Registers (SR1/SR2/SR3), Quad Enable (QE) bit management, 4 KB Sector Erase,
  *   page-aligned/multi-page Quad Program (0x32), Fast Read Quad I/O (0xEB), and
  *   Memory-Mapped XIP mode (0x90000000).
  *******************************************************************************************
  */

#ifndef INC_W25Q64_QSPI_H_
#define INC_W25Q64_QSPI_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "main.h"

/* =======================================================================================
   MEMORY GEOMETRY & HARDWARE CONSTANTS (WINBOND W25Q64JV — 64 MBIT / 8 MB)
   ======================================================================================= */
#define W25Q64_FLASH_SIZE_BYTES               (0x00800000U) /* 8 MB total (8,388,608 bytes) */
#define W25Q64_BLOCK_64K_SIZE_BYTES           (0x00010000U) /* 64 KB block size */
#define W25Q64_SECTOR_SIZE_BYTES              (0x00001000U) /* 4 KB erasable sector size */
#define W25Q64_PAGE_SIZE_BYTES                (0x00000100U) /* 256 B programmable page size */
#define W25Q64_UNIQUE_ID_LENGTH               (8U)          /* 64-bit factory Unique ID */
#define W25Q64_MEMORY_MAPPED_BASE_ADDR        (0x90000000U) /* STM32H7 QSPI XIP base address */

/* =======================================================================================
   JEDEC IDENTIFICATION CONSTANTS
   ======================================================================================= */
#define W25Q64_JEDEC_MANUFACTURER_WINBOND     (0xEFU)
#define W25Q64_JEDEC_MEMTYPE_IQ               (0x40U)       /* Standard / Dual / Quad SPI */
#define W25Q64_JEDEC_MEMTYPE_IM               (0x70U)       /* DTR / QPI variant */
#define W25Q64_JEDEC_CAPACITY_64MBIT          (0x17U)       /* 2^23 bytes = 8 MB */
#define W25Q64_JEDEC_ID_IQ                    (0x00EF4017U)
#define W25Q64_JEDEC_ID_IM                    (0x00EF7017U)

/* =======================================================================================
   W25Q64JV INSTRUCTION SET (DATASHEET SECTION 8.1)
   ======================================================================================= */
#define W25Q64_CMD_WRITE_ENABLE               (0x06U)
#define W25Q64_CMD_VOLATILE_SR_WRITE_ENABLE   (0x50U)
#define W25Q64_CMD_WRITE_DISABLE              (0x04U)

#define W25Q64_CMD_READ_STATUS_REG1           (0x05U)
#define W25Q64_CMD_READ_STATUS_REG2           (0x35U)
#define W25Q64_CMD_READ_STATUS_REG3           (0x15U)
#define W25Q64_CMD_WRITE_STATUS_REG2          (0x31U)

#define W25Q64_CMD_PAGE_PROGRAM               (0x02U)
#define W25Q64_CMD_QUAD_INPUT_PAGE_PROGRAM    (0x32U)
#define W25Q64_CMD_SECTOR_ERASE_4K            (0x20U)
#define W25Q64_CMD_BLOCK_ERASE_64K            (0xD8U)
#define W25Q64_CMD_CHIP_ERASE                 (0xC7U)

#define W25Q64_CMD_FAST_READ_QUAD_IO          (0xEBU)
#define W25Q64_CMD_READ_JEDEC_ID              (0x9FU)
#define W25Q64_CMD_READ_UNIQUE_ID             (0x4BU)

#define W25Q64_CMD_ENABLE_RESET               (0x66U)
#define W25Q64_CMD_RESET_DEVICE               (0x99U)

/* =======================================================================================
   STATUS REGISTER BIT MASKS & TIMING CONSTANTS
   ======================================================================================= */
#define W25Q64_SR1_BUSY_MASK                  (0x01U) /* Erase/Write In Progress (BUSY) */
#define W25Q64_SR1_WEL_MASK                   (0x02U) /* Write Enable Latch (WEL) */
#define W25Q64_SR2_QE_MASK                    (0x02U) /* Quad Enable (QE) bit */

#define W25Q64_FAST_READ_QUAD_IO_DUMMY_CYCLES (4U)    /* 2 mode clocks (0xFF) + 4 dummy = 6 total */
#define W25Q64_FAST_READ_QUAD_IO_MODE_NORMAL  (0xFFU) /* M7-M0 = 0xFF (no continuous read) */
#define W25Q64_UNIQUE_ID_DUMMY_CYCLES         (32U)   /* 4 dummy bytes on 1-line SPI */

#define W25Q64_TIMEOUT_DEFAULT_MS             (1000U)
#define W25Q64_TIMEOUT_SECTOR_ERASE_MS        (500U)
#define W25Q64_TIMEOUT_BLOCK_ERASE_MS         (2500U)
#define W25Q64_TIMEOUT_CHIP_ERASE_MS          (100000U)

/* =======================================================================================
   ENUMERATIONS & DATA STRUCTURES (ST TAXONOMY)
   ======================================================================================= */

/**
  * @brief W25Q64 driver strongly-typed status codes.
  */
typedef enum
{
    W25Q64_OK          = 0x00U, /* Operation completed successfully */
    W25Q64_ERR_PARAM   = 0x01U, /* Invalid argument or NULL pointer */
    W25Q64_ERR_COMM    = 0x02U, /* QSPI HAL peripheral communication error */
    W25Q64_ERR_TIMEOUT = 0x03U, /* Flash BUSY or HAL timeout expired */
    W25Q64_ERR_ID      = 0x04U, /* Unexpected JEDEC ID (device absent or wrong chip) */
    W25Q64_ERR_STATE   = 0x05U, /* Invalid state (e.g. write while in Memory-Mapped mode) */
    W25Q64_ERR_ADDR    = 0x06U  /* Address or length exceeds 8 MB flash boundary */
} W25Q64_StatusTypeDef;

/**
  * @brief Active operating mode of the QSPI Flash driver.
  */
typedef enum
{
    W25Q64_MODE_INDIRECT      = 0x00U, /* Indirect command/data transfer mode */
    W25Q64_MODE_MEMORY_MAPPED = 0x01U  /* Memory-Mapped XIP mode @ 0x90000000 */
} W25Q64_ModeTypeDef;

/**
  * @brief Decoded JEDEC ID structure returned by command 0x9F.
  */
typedef struct
{
    uint8_t  manufacturerId; /* Expected: 0xEF (Winbond) */
    uint8_t  memoryType;     /* Expected: 0x40 (IQ) or 0x70 (IM) */
    uint8_t  capacityId;     /* Expected: 0x17 (64 Mbit / 8 MB) */
    uint32_t rawId;          /* Combined 24-bit ID: (Mfg << 16) | (Type << 8) | Cap */
} W25Q64_JedecIdTypeDef;

/**
  * @brief W25Q64 QSPI Driver Handle Structure (Multi-instance, DI compliant).
  */
typedef struct
{
    QSPI_HandleTypeDef   *pHqspi;                              /* Injected HAL QSPI handle */
    W25Q64_JedecIdTypeDef jedecId;                             /* Verified JEDEC ID */
    uint8_t               uniqueId[W25Q64_UNIQUE_ID_LENGTH];   /* 64-bit factory Unique ID */
    W25Q64_ModeTypeDef    mode;                                /* Indirect vs Memory-Mapped */
    bool                  isInitialized;                       /* True after successful Init */
    bool                  isQuadEnabled;                       /* Cached SR2.QE state */
} W25Q64_HandleTypeDef;

/* =======================================================================================
   PUBLIC API PROTOTYPES
   ======================================================================================= */

/* --- Initialization & Identification --- */
W25Q64_StatusTypeDef W25Q64_Init(W25Q64_HandleTypeDef *pHandle, QSPI_HandleTypeDef *pHqspi);
W25Q64_StatusTypeDef W25Q64_Reset(W25Q64_HandleTypeDef *pHandle);
W25Q64_StatusTypeDef W25Q64_ReadJedecId(W25Q64_HandleTypeDef *pHandle, W25Q64_JedecIdTypeDef *pJedecId);
W25Q64_StatusTypeDef W25Q64_ReadUniqueId(W25Q64_HandleTypeDef *pHandle, uint8_t pUid[W25Q64_UNIQUE_ID_LENGTH]);

/* --- Status & Quad Mode Control --- */
W25Q64_StatusTypeDef W25Q64_ReadStatusReg(W25Q64_HandleTypeDef *pHandle, uint8_t regCmd, uint8_t *pStatus);
W25Q64_StatusTypeDef W25Q64_EnableQuadMode(W25Q64_HandleTypeDef *pHandle);

/* --- Indirect Read, Erase & Program --- */
W25Q64_StatusTypeDef W25Q64_ReadQuad(W25Q64_HandleTypeDef *pHandle, uint32_t address, uint8_t *pBuf, uint32_t length);
W25Q64_StatusTypeDef W25Q64_EraseSector4K(W25Q64_HandleTypeDef *pHandle, uint32_t address);
W25Q64_StatusTypeDef W25Q64_EraseBlock64K(W25Q64_HandleTypeDef *pHandle, uint32_t address);
W25Q64_StatusTypeDef W25Q64_WriteData(W25Q64_HandleTypeDef *pHandle, uint32_t address, const uint8_t *pData, uint32_t length);

/* --- Memory-Mapped XIP Mode (0x90000000) --- */
W25Q64_StatusTypeDef W25Q64_EnableMemoryMapped(W25Q64_HandleTypeDef *pHandle);
W25Q64_StatusTypeDef W25Q64_AbortMemoryMapped(W25Q64_HandleTypeDef *pHandle);

/* --- Diagnostics --- */
const char *W25Q64_GetStatusString(W25Q64_StatusTypeDef status);

#ifdef __cplusplus
}
#endif

#endif /* INC_W25Q64_QSPI_H_ */
