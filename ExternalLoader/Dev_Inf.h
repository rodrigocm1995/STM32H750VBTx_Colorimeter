/**
  ******************************************************************************
  * @file           : Dev_Inf.h
  * @brief          : STM32CubeProgrammer External Loader StorageInfo Definition
  ******************************************************************************
  */

#ifndef DEV_INF_H_
#define DEV_INF_H_

#include <stdint.h>

#define MCU_FLASH   (1U)
#define NAND_FLASH  (2U)
#define NOR_FLASH   (3U)
#define SRAM        (4U)
#define PSRAM       (5U)
#define PC_CARD     (6U)
#define SPI_FLASH   (7U)
#define I2C_FLASH   (8U)
#define SDRAM       (9U)
#define I2C_EEPROM  (10U)

#define SECTOR_NUM  (10U)

struct DeviceSectors
{
    uint32_t SectorNum;   /* Number of sectors */
    uint32_t SectorSize;  /* Sector size in bytes */
};

struct StorageInfo
{
    char                 DeviceName[100];      /* Device name and description */
    uint16_t             DeviceType;           /* Device type (NOR_FLASH) */
    uint32_t             DeviceStartAddress;   /* Base address (0x90000000) */
    uint32_t             DeviceSize;           /* Total size in bytes (8 MB) */
    uint32_t             PageSize;             /* Programming page size (256 B) */
    uint8_t              EraseValue;           /* Erased byte value (0xFF) */
    struct DeviceSectors sectors[SECTOR_NUM];  /* Sector geometry table */
};

#endif /* DEV_INF_H_ */
