/**
  ******************************************************************************
  * @file           : boot_qspi_uart.c
  * @brief          : Implementacion del actualizador UART CRC-32 para W25Q64JV.
  ******************************************************************************
  */

#include "boot_qspi_uart.h"
#include <string.h>

static uint8_t s_rxChunk[BOOT_UART_CHUNK_BYTES];
static uint8_t s_verifyChunk[BOOT_UART_CHUNK_BYTES];

static uint32_t Boot_Crc32Update(uint32_t crc, const uint8_t *pData, uint32_t len)
{
    for (uint32_t i = 0U; i < len; i++)
    {
        crc ^= (uint32_t)pData[i];
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc = (crc >> 1U) ^ 0xEDB88320U;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }
    return crc;
}

static uint32_t Boot_Crc32(const uint8_t *pData, uint32_t len)
{
    return ~Boot_Crc32Update(0xFFFFFFFFU, pData, len);
}

static bool Boot_UartSendTag(UART_HandleTypeDef *pHuart, const char tag[4])
{
    return (HAL_UART_Transmit(pHuart, (uint8_t *)tag, 4U, 1000U) == HAL_OK);
}

static bool Boot_UartRecvExact(UART_HandleTypeDef *pHuart, uint8_t *pBuf, uint32_t len, uint32_t timeoutMs)
{
    uint32_t received = 0U;
    uint32_t tStart   = HAL_GetTick();

    while (received < len)
    {
        uint32_t elapsed = HAL_GetTick() - tStart;
        if (elapsed >= timeoutMs)
        {
            return false;
        }

        uint32_t remTimeout = timeoutMs - elapsed;
        uint16_t step       = ((len - received) > 1024U) ? 1024U : (uint16_t)(len - received);

        if (HAL_UART_Receive(pHuart, &pBuf[received], step, remTimeout) != HAL_OK)
        {
            return false;
        }
        received += step;
    }

    return true;
}

static uint32_t Boot_ReadU32LE(const uint8_t b[4])
{
    return ((uint32_t)b[0]) |
           (((uint32_t)b[1]) << 8U) |
           (((uint32_t)b[2]) << 16U) |
           (((uint32_t)b[3]) << 24U);
}

bool Boot_WaitForSync(UART_HandleTypeDef *pHuart, uint32_t timeoutMs)
{
    if (pHuart == NULL)
    {
        return false;
    }

    static const uint8_t kSync[4] = { 'Q', 'F', 'L', 'H' };
    uint8_t  matched = 0U;
    uint32_t tStart  = HAL_GetTick();

    /* Limpiar errores/overrun previos del receptor UART */
    __HAL_UART_CLEAR_OREFLAG(pHuart);

    while ((HAL_GetTick() - tStart) < timeoutMs)
    {
        uint8_t byte = 0U;
        if (HAL_UART_Receive(pHuart, &byte, 1U, 10U) == HAL_OK)
        {
            if (byte == kSync[matched])
            {
                matched++;
                if (matched == 4U)
                {
                    return true;
                }
            }
            else
            {
                matched = (byte == kSync[0]) ? 1U : 0U;
            }
        }
    }

    return false;
}

bool Boot_RunUartUpdater(UART_HandleTypeDef *pHuart, StorageManager_HandleTypeDef *pStorage)
{
    if (pHuart == NULL || pStorage == NULL || !pStorage->isReady)
    {
        return false;
    }

    /* Asegurar modo Indirecto antes de borrar/escribir W25Q64JV */
    if (pStorage->hFlash.mode == W25Q64_MODE_MEMORY_MAPPED)
    {
        (void)StorageManager_ExitXip(pStorage);
    }

    /* 1. Confirmar handshake al PC */
    if (!Boot_UartSendTag(pHuart, "RDY!"))
    {
        return false;
    }

    /* 2. Recibir cabecera de 12 bytes: [imageSize][imageCrc32][baseOffset] */
    uint8_t hdr[12];
    if (!Boot_UartRecvExact(pHuart, hdr, sizeof(hdr), 5000U))
    {
        (void)Boot_UartSendTag(pHuart, "ERR!");
        return false;
    }

    uint32_t imageSize  = Boot_ReadU32LE(&hdr[0]);
    uint32_t imageCrc32 = Boot_ReadU32LE(&hdr[4]);
    uint32_t baseOffset = Boot_ReadU32LE(&hdr[8]);

    if (imageSize == 0U ||
        (baseOffset & (W25Q64_SECTOR_SIZE_BYTES - 1U)) != 0U ||
        baseOffset >= BOOT_XIP_MAX_APP_BYTES ||
        imageSize > (BOOT_XIP_MAX_APP_BYTES - baseOffset))
    {
        (void)Boot_UartSendTag(pHuart, "ERR!");
        return false;
    }

    /* 3. Borrar bloques de 64 KB / sectores de 4 KB exactos que cubren la imagen */
    uint32_t eraseCursor = baseOffset;
    uint32_t eraseEnd    = baseOffset + imageSize;
    while (eraseCursor < eraseEnd)
    {
        W25Q64_StatusTypeDef st;
        if (((eraseCursor & (W25Q64_BLOCK_64K_SIZE_BYTES - 1U)) == 0U) &&
            ((eraseEnd - eraseCursor) >= W25Q64_BLOCK_64K_SIZE_BYTES))
        {
            st = W25Q64_EraseBlock64K(&pStorage->hFlash, eraseCursor);
            eraseCursor += W25Q64_BLOCK_64K_SIZE_BYTES;
        }
        else
        {
            st = W25Q64_EraseSector4K(&pStorage->hFlash, eraseCursor);
            eraseCursor += W25Q64_SECTOR_SIZE_BYTES;
        }

        if (st != W25Q64_OK)
        {
            (void)Boot_UartSendTag(pHuart, "ERR!");
            return false;
        }
    }

    if (!Boot_UartSendTag(pHuart, "ERS!"))
    {
        return false;
    }

    /* 4. Recepcion, programacion Quad y verificacion byte-a-byte por bloques de hasta 4 KB */
    uint32_t written    = 0U;
    uint32_t runningCrc = 0xFFFFFFFFU;

    while (written < imageSize)
    {
        uint8_t lenBytes[4];
        if (!Boot_UartRecvExact(pHuart, lenBytes, 4U, 5000U))
        {
            return false;
        }

        uint32_t chunkLen = Boot_ReadU32LE(lenBytes);
        if (chunkLen == 0U || chunkLen > BOOT_UART_CHUNK_BYTES || (written + chunkLen) > imageSize)
        {
            (void)Boot_UartSendTag(pHuart, "ERR!");
            return false;
        }

        if (!Boot_UartRecvExact(pHuart, s_rxChunk, chunkLen, 5000U))
        {
            return false;
        }

        uint8_t crcBytes[4];
        if (!Boot_UartRecvExact(pHuart, crcBytes, 4U, 5000U))
        {
            return false;
        }

        uint32_t rxCrc   = Boot_ReadU32LE(crcBytes);
        uint32_t calcCrc = Boot_Crc32(s_rxChunk, chunkLen);
        if (rxCrc != calcCrc)
        {
            /* Error de transmision UART: solicitar retransmision del bloque */
            (void)Boot_UartSendTag(pHuart, "NAK!");
            continue;
        }

        uint32_t targetAddr = baseOffset + written;
        if (W25Q64_WriteData(&pStorage->hFlash, targetAddr, s_rxChunk, chunkLen) != W25Q64_OK)
        {
            (void)Boot_UartSendTag(pHuart, "ERR!");
            return false;
        }

        if (W25Q64_ReadQuad(&pStorage->hFlash, targetAddr, s_verifyChunk, chunkLen) != W25Q64_OK ||
            memcmp(s_rxChunk, s_verifyChunk, chunkLen) != 0)
        {
            (void)Boot_UartSendTag(pHuart, "ERR!");
            return false;
        }

        runningCrc = Boot_Crc32Update(runningCrc, s_verifyChunk, chunkLen);
        written   += chunkLen;

        if (!Boot_UartSendTag(pHuart, "ACK!"))
        {
            return false;
        }
    }

    /* 5. Confirmacion final de CRC-32 completo de la imagen grabada */
    if ((~runningCrc) != imageCrc32)
    {
        (void)Boot_UartSendTag(pHuart, "CERR");
        return false;
    }

    (void)Boot_UartSendTag(pHuart, "OK!!");
    return true;
}
