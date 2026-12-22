/**
  *******************************************************************************************
  * @file           : w25q64_qspi.c
  * @brief          : Modular QUADSPI NOR Flash Driver Implementation for Winbond W25Q64JV
  *******************************************************************************************
  */

#include "w25q64_qspi.h"
#include <stddef.h>
#include <string.h>

/* =======================================================================================
   INTERNAL HELPER FUNCTIONS
   ======================================================================================= */

/**
  * @brief  Map HAL status code to strongly-typed W25Q64 status.
  */
static inline W25Q64_StatusTypeDef W25Q64_MapHalStatus(HAL_StatusTypeDef halStatus)
{
    if (halStatus == HAL_OK)
    {
        return W25Q64_OK;
    }
    if (halStatus == HAL_TIMEOUT)
    {
        return W25Q64_ERR_TIMEOUT;
    }
    return W25Q64_ERR_COMM;
}

/**
  * @brief  Validate that the handle is non-null, bound to QSPI, and in Indirect mode.
  */
static inline W25Q64_StatusTypeDef W25Q64_ValidateIndirectState(const W25Q64_HandleTypeDef *pHandle)
{
    if (pHandle == NULL || pHandle->pHqspi == NULL)
    {
        return W25Q64_ERR_PARAM;
    }
    if (pHandle->mode != W25Q64_MODE_INDIRECT)
    {
        return W25Q64_ERR_STATE;
    }
    return W25Q64_OK;
}

/**
  * @brief  Hardware auto-polling on SR1.BUSY until the internal Flash operation completes.
  */
static W25Q64_StatusTypeDef W25Q64_AutoPollingMemReady(W25Q64_HandleTypeDef *pHandle, uint32_t timeoutMs)
{
    QSPI_CommandTypeDef     cmd = {0};
    QSPI_AutoPollingTypeDef cfg = {0};

    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_READ_STATUS_REG1;
    cmd.AddressMode       = QSPI_ADDRESS_NONE;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_1_LINE;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    cfg.Match           = 0x00U;
    cfg.Mask            = W25Q64_SR1_BUSY_MASK;
    cfg.MatchMode       = QSPI_MATCH_MODE_AND;
    cfg.StatusBytesSize = 1U;
    cfg.Interval        = 0x10U;
    cfg.AutomaticStop   = QSPI_AUTOMATIC_STOP_ENABLE;

    return W25Q64_MapHalStatus(HAL_QSPI_AutoPolling(pHandle->pHqspi, &cmd, &cfg, timeoutMs));
}

/**
  * @brief  Send Write Enable (0x06) and verify SR1.WEL == 1 via hardware auto-polling.
  */
static W25Q64_StatusTypeDef W25Q64_WriteEnable(W25Q64_HandleTypeDef *pHandle)
{
    QSPI_CommandTypeDef     cmd = {0};
    QSPI_AutoPollingTypeDef cfg = {0};

    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_WRITE_ENABLE;
    cmd.AddressMode       = QSPI_ADDRESS_NONE;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_NONE;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    W25Q64_StatusTypeDef status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* Confirm WEL bit latched in Status Register 1 */
    cmd.Instruction = W25Q64_CMD_READ_STATUS_REG1;
    cmd.DataMode    = QSPI_DATA_1_LINE;

    cfg.Match           = W25Q64_SR1_WEL_MASK;
    cfg.Mask            = W25Q64_SR1_WEL_MASK;
    cfg.MatchMode       = QSPI_MATCH_MODE_AND;
    cfg.StatusBytesSize = 1U;
    cfg.Interval        = 0x10U;
    cfg.AutomaticStop   = QSPI_AUTOMATIC_STOP_ENABLE;

    return W25Q64_MapHalStatus(
        HAL_QSPI_AutoPolling(pHandle->pHqspi, &cmd, &cfg, W25Q64_TIMEOUT_DEFAULT_MS));
}

/**
  * @brief  Program up to 256 bytes within a single page boundary using Quad Input Page Program (0x32).
  */
static W25Q64_StatusTypeDef W25Q64_WriteSinglePage(W25Q64_HandleTypeDef *pHandle,
                                                   uint32_t address,
                                                   const uint8_t *pData,
                                                   uint32_t length)
{
    W25Q64_StatusTypeDef status = W25Q64_WriteEnable(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = pHandle->isQuadEnabled ? W25Q64_CMD_QUAD_INPUT_PAGE_PROGRAM : W25Q64_CMD_PAGE_PROGRAM;
    cmd.AddressMode       = QSPI_ADDRESS_1_LINE;
    cmd.AddressSize       = QSPI_ADDRESS_24_BITS;
    cmd.Address           = address;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = pHandle->isQuadEnabled ? QSPI_DATA_4_LINES : QSPI_DATA_1_LINE;
    cmd.NbData            = length;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* HAL_QSPI_Transmit takes non-const pointer by signature; data is read-only */
    status = W25Q64_MapHalStatus(
        HAL_QSPI_Transmit(pHandle->pHqspi, (uint8_t *)pData, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    return W25Q64_AutoPollingMemReady(pHandle, W25Q64_TIMEOUT_DEFAULT_MS);
}

/* =======================================================================================
   INITIALIZATION & IDENTIFICATION
   ======================================================================================= */

W25Q64_StatusTypeDef W25Q64_Init(W25Q64_HandleTypeDef *pHandle, QSPI_HandleTypeDef *pHqspi)
{
    if (pHandle == NULL || pHqspi == NULL)
    {
        return W25Q64_ERR_PARAM;
    }

    memset(pHandle, 0, sizeof(*pHandle));
    pHandle->pHqspi = pHqspi;
    pHandle->mode   = W25Q64_MODE_INDIRECT;

    /* 1. Software Reset (0x66 + 0x99) to ensure clean known state */
    W25Q64_StatusTypeDef status = W25Q64_Reset(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* 2. Read & verify JEDEC ID (Expected: 0xEF4017 for W25Q64JV-IQ or 0xEF7017 for IM) */
    status = W25Q64_ReadJedecId(pHandle, &pHandle->jedecId);
    if (status != W25Q64_OK)
    {
        return status;
    }

    if (pHandle->jedecId.manufacturerId != W25Q64_JEDEC_MANUFACTURER_WINBOND ||
        pHandle->jedecId.capacityId     != W25Q64_JEDEC_CAPACITY_64MBIT ||
        (pHandle->jedecId.memoryType    != W25Q64_JEDEC_MEMTYPE_IQ &&
         pHandle->jedecId.memoryType    != W25Q64_JEDEC_MEMTYPE_IM))
    {
        return W25Q64_ERR_ID;
    }

    /* 3. Read 64-bit factory Unique ID (non-fatal if skipped, but verified here) */
    status = W25Q64_ReadUniqueId(pHandle, pHandle->uniqueId);
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* 4. Ensure Quad Enable (QE) bit in Status Register 2 is active */
    status = W25Q64_EnableQuadMode(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    pHandle->isInitialized = true;
    return W25Q64_OK;
}

W25Q64_StatusTypeDef W25Q64_Reset(W25Q64_HandleTypeDef *pHandle)
{
    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_ENABLE_RESET;
    cmd.AddressMode       = QSPI_ADDRESS_NONE;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_NONE;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    cmd.Instruction = W25Q64_CMD_RESET_DEVICE;
    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* W25Q64JV datasheet tRST <= 30 us; wait 1 ms conservatively */
    HAL_Delay(1U);
    return W25Q64_AutoPollingMemReady(pHandle, W25Q64_TIMEOUT_DEFAULT_MS);
}

W25Q64_StatusTypeDef W25Q64_ReadJedecId(W25Q64_HandleTypeDef *pHandle, W25Q64_JedecIdTypeDef *pJedecId)
{
    if (pJedecId == NULL)
    {
        return W25Q64_ERR_PARAM;
    }

    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    QSPI_CommandTypeDef cmd = {0};
    uint8_t rxBuf[3] = {0U, 0U, 0U};

    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_READ_JEDEC_ID;
    cmd.AddressMode       = QSPI_ADDRESS_NONE;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_1_LINE;
    cmd.NbData            = sizeof(rxBuf);
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Receive(pHandle->pHqspi, rxBuf, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    pJedecId->manufacturerId = rxBuf[0];
    pJedecId->memoryType     = rxBuf[1];
    pJedecId->capacityId     = rxBuf[2];
    pJedecId->rawId          = ((uint32_t)rxBuf[0] << 16) |
                               ((uint32_t)rxBuf[1] << 8)  |
                               ((uint32_t)rxBuf[2]);
    return W25Q64_OK;
}

W25Q64_StatusTypeDef W25Q64_ReadUniqueId(W25Q64_HandleTypeDef *pHandle, uint8_t pUid[W25Q64_UNIQUE_ID_LENGTH])
{
    if (pUid == NULL)
    {
        return W25Q64_ERR_PARAM;
    }

    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_READ_UNIQUE_ID;
    cmd.AddressMode       = QSPI_ADDRESS_NONE;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_1_LINE;
    cmd.NbData            = W25Q64_UNIQUE_ID_LENGTH;
    cmd.DummyCycles       = W25Q64_UNIQUE_ID_DUMMY_CYCLES;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    return W25Q64_MapHalStatus(
        HAL_QSPI_Receive(pHandle->pHqspi, pUid, W25Q64_TIMEOUT_DEFAULT_MS));
}

/* =======================================================================================
   STATUS REGISTERS & QUAD MODE CONTROL
   ======================================================================================= */

W25Q64_StatusTypeDef W25Q64_ReadStatusReg(W25Q64_HandleTypeDef *pHandle, uint8_t regCmd, uint8_t *pStatus)
{
    if (pStatus == NULL)
    {
        return W25Q64_ERR_PARAM;
    }
    if (regCmd != W25Q64_CMD_READ_STATUS_REG1 &&
        regCmd != W25Q64_CMD_READ_STATUS_REG2 &&
        regCmd != W25Q64_CMD_READ_STATUS_REG3)
    {
        return W25Q64_ERR_PARAM;
    }

    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = regCmd;
    cmd.AddressMode       = QSPI_ADDRESS_NONE;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_1_LINE;
    cmd.NbData            = 1U;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    return W25Q64_MapHalStatus(
        HAL_QSPI_Receive(pHandle->pHqspi, pStatus, W25Q64_TIMEOUT_DEFAULT_MS));
}

W25Q64_StatusTypeDef W25Q64_EnableQuadMode(W25Q64_HandleTypeDef *pHandle)
{
    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    uint8_t sr2 = 0U;
    status = W25Q64_ReadStatusReg(pHandle, W25Q64_CMD_READ_STATUS_REG2, &sr2);
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* Avoid unnecessary non-volatile write cycle if QE bit is already set */
    if ((sr2 & W25Q64_SR2_QE_MASK) != 0U)
    {
        pHandle->isQuadEnabled = true;
        return W25Q64_OK;
    }

    status = W25Q64_WriteEnable(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    sr2 |= W25Q64_SR2_QE_MASK;

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_WRITE_STATUS_REG2;
    cmd.AddressMode       = QSPI_ADDRESS_NONE;
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_1_LINE;
    cmd.NbData            = 1U;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Transmit(pHandle->pHqspi, &sr2, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    status = W25Q64_AutoPollingMemReady(pHandle, W25Q64_TIMEOUT_DEFAULT_MS);
    if (status != W25Q64_OK)
    {
        return status;
    }

    /* Read back SR2 to verify QE latched */
    sr2 = 0U;
    status = W25Q64_ReadStatusReg(pHandle, W25Q64_CMD_READ_STATUS_REG2, &sr2);
    if (status != W25Q64_OK)
    {
        return status;
    }

    pHandle->isQuadEnabled = ((sr2 & W25Q64_SR2_QE_MASK) != 0U);
    return pHandle->isQuadEnabled ? W25Q64_OK : W25Q64_ERR_COMM;
}

/* =======================================================================================
   INDIRECT READ, ERASE & PROGRAM
   ======================================================================================= */

W25Q64_StatusTypeDef W25Q64_ReadQuad(W25Q64_HandleTypeDef *pHandle, uint32_t address, uint8_t *pBuf, uint32_t length)
{
    if (pBuf == NULL || length == 0U)
    {
        return W25Q64_ERR_PARAM;
    }
    if (address >= W25Q64_FLASH_SIZE_BYTES || length > (W25Q64_FLASH_SIZE_BYTES - address))
    {
        return W25Q64_ERR_ADDR;
    }

    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }
    if (!pHandle->isQuadEnabled)
    {
        return W25Q64_ERR_STATE;
    }

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode    = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction        = W25Q64_CMD_FAST_READ_QUAD_IO;
    cmd.AddressMode        = QSPI_ADDRESS_4_LINES;
    cmd.AddressSize        = QSPI_ADDRESS_24_BITS;
    cmd.Address            = address;
    cmd.AlternateByteMode  = QSPI_ALTERNATE_BYTES_4_LINES;
    cmd.AlternateBytesSize = QSPI_ALTERNATE_BYTES_8_BITS;
    cmd.AlternateBytes     = W25Q64_FAST_READ_QUAD_IO_MODE_NORMAL;
    cmd.DataMode           = QSPI_DATA_4_LINES;
    cmd.NbData             = length;
    cmd.DummyCycles        = W25Q64_FAST_READ_QUAD_IO_DUMMY_CYCLES;
    cmd.DdrMode            = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle   = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode           = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    return W25Q64_MapHalStatus(
        HAL_QSPI_Receive(pHandle->pHqspi, pBuf, W25Q64_TIMEOUT_DEFAULT_MS));
}

W25Q64_StatusTypeDef W25Q64_EraseSector4K(W25Q64_HandleTypeDef *pHandle, uint32_t address)
{
    if (address >= W25Q64_FLASH_SIZE_BYTES)
    {
        return W25Q64_ERR_ADDR;
    }

    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    status = W25Q64_WriteEnable(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_SECTOR_ERASE_4K;
    cmd.AddressMode       = QSPI_ADDRESS_1_LINE;
    cmd.AddressSize       = QSPI_ADDRESS_24_BITS;
    cmd.Address           = address & ~(W25Q64_SECTOR_SIZE_BYTES - 1U);
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_NONE;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    return W25Q64_AutoPollingMemReady(pHandle, W25Q64_TIMEOUT_SECTOR_ERASE_MS);
}

W25Q64_StatusTypeDef W25Q64_EraseBlock64K(W25Q64_HandleTypeDef *pHandle, uint32_t address)
{
    if (address >= W25Q64_FLASH_SIZE_BYTES)
    {
        return W25Q64_ERR_ADDR;
    }

    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    status = W25Q64_WriteEnable(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    QSPI_CommandTypeDef cmd = {0};
    cmd.InstructionMode   = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction       = W25Q64_CMD_BLOCK_ERASE_64K;
    cmd.AddressMode       = QSPI_ADDRESS_1_LINE;
    cmd.AddressSize       = QSPI_ADDRESS_24_BITS;
    cmd.Address           = address & ~(W25Q64_BLOCK_64K_SIZE_BYTES - 1U);
    cmd.AlternateByteMode = QSPI_ALTERNATE_BYTES_NONE;
    cmd.DataMode          = QSPI_DATA_NONE;
    cmd.DummyCycles       = 0U;
    cmd.DdrMode           = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle  = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode          = QSPI_SIOO_INST_EVERY_CMD;

    status = W25Q64_MapHalStatus(
        HAL_QSPI_Command(pHandle->pHqspi, &cmd, W25Q64_TIMEOUT_DEFAULT_MS));
    if (status != W25Q64_OK)
    {
        return status;
    }

    return W25Q64_AutoPollingMemReady(pHandle, W25Q64_TIMEOUT_BLOCK_ERASE_MS);
}

W25Q64_StatusTypeDef W25Q64_WriteData(W25Q64_HandleTypeDef *pHandle,
                                      uint32_t address,
                                      const uint8_t *pData,
                                      uint32_t length)
{
    if (pData == NULL || length == 0U)
    {
        return W25Q64_ERR_PARAM;
    }
    if (address >= W25Q64_FLASH_SIZE_BYTES || length > (W25Q64_FLASH_SIZE_BYTES - address))
    {
        return W25Q64_ERR_ADDR;
    }

    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }

    uint32_t currentAddr = address;
    uint32_t remaining   = length;
    const uint8_t *pSrc  = pData;

    /* Automatically split writes across 256-byte page boundaries to prevent wrap-around */
    while (remaining > 0U)
    {
        uint32_t pageOffset = currentAddr % W25Q64_PAGE_SIZE_BYTES;
        uint32_t chunk      = W25Q64_PAGE_SIZE_BYTES - pageOffset;
        if (chunk > remaining)
        {
            chunk = remaining;
        }

        status = W25Q64_WriteSinglePage(pHandle, currentAddr, pSrc, chunk);
        if (status != W25Q64_OK)
        {
            return status;
        }

        currentAddr += chunk;
        pSrc        += chunk;
        remaining   -= chunk;
    }

    return W25Q64_OK;
}

/* =======================================================================================
   MEMORY-MAPPED XIP MODE (0x90000000)
   ======================================================================================= */

W25Q64_StatusTypeDef W25Q64_EnableMemoryMapped(W25Q64_HandleTypeDef *pHandle)
{
    W25Q64_StatusTypeDef status = W25Q64_ValidateIndirectState(pHandle);
    if (status != W25Q64_OK)
    {
        return status;
    }
    if (!pHandle->isQuadEnabled)
    {
        return W25Q64_ERR_STATE;
    }

    QSPI_CommandTypeDef      cmd    = {0};
    QSPI_MemoryMappedTypeDef memCfg = {0};

    cmd.InstructionMode    = QSPI_INSTRUCTION_1_LINE;
    cmd.Instruction        = W25Q64_CMD_FAST_READ_QUAD_IO;
    cmd.AddressMode        = QSPI_ADDRESS_4_LINES;
    cmd.AddressSize        = QSPI_ADDRESS_24_BITS;
    cmd.AlternateByteMode  = QSPI_ALTERNATE_BYTES_4_LINES;
    cmd.AlternateBytesSize = QSPI_ALTERNATE_BYTES_8_BITS;
    cmd.AlternateBytes     = W25Q64_FAST_READ_QUAD_IO_MODE_NORMAL;
    cmd.DataMode           = QSPI_DATA_4_LINES;
    cmd.DummyCycles        = W25Q64_FAST_READ_QUAD_IO_DUMMY_CYCLES;
    cmd.DdrMode            = QSPI_DDR_MODE_DISABLE;
    cmd.DdrHoldHalfCycle   = QSPI_DDR_HHC_ANALOG_DELAY;
    cmd.SIOOMode           = QSPI_SIOO_INST_EVERY_CMD;

    memCfg.TimeOutActivation = QSPI_TIMEOUT_COUNTER_DISABLE;
    memCfg.TimeOutPeriod     = 0U;

    status = W25Q64_MapHalStatus(HAL_QSPI_MemoryMapped(pHandle->pHqspi, &cmd, &memCfg));
    if (status == W25Q64_OK)
    {
        pHandle->mode = W25Q64_MODE_MEMORY_MAPPED;
    }
    return status;
}

W25Q64_StatusTypeDef W25Q64_AbortMemoryMapped(W25Q64_HandleTypeDef *pHandle)
{
    if (pHandle == NULL || pHandle->pHqspi == NULL)
    {
        return W25Q64_ERR_PARAM;
    }

    W25Q64_StatusTypeDef status = W25Q64_MapHalStatus(HAL_QSPI_Abort(pHandle->pHqspi));
    if (status == W25Q64_OK)
    {
        pHandle->mode = W25Q64_MODE_INDIRECT;
    }
    return status;
}

/* =======================================================================================
   DIAGNOSTICS
   ======================================================================================= */

const char *W25Q64_GetStatusString(W25Q64_StatusTypeDef status)
{
    switch (status)
    {
        case W25Q64_OK:          return "OK";
        case W25Q64_ERR_PARAM:   return "Invalid Parameter";
        case W25Q64_ERR_COMM:    return "QSPI Communication Error";
        case W25Q64_ERR_TIMEOUT: return "Flash Timeout";
        case W25Q64_ERR_ID:      return "Unexpected JEDEC ID";
        case W25Q64_ERR_STATE:   return "Invalid Driver State";
        case W25Q64_ERR_ADDR:    return "Address Out of Range";
        default:                 return "Unknown Error";
    }
}
