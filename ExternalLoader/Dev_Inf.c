/**
  ******************************************************************************
  * @file           : Dev_Inf.c
  * @brief          : Winbond W25Q64JV (8 MB) Device Descriptor for FANKE FK750M1
  ******************************************************************************
  */

#include "Dev_Inf.h"

__attribute__((section(".DeviceInfo"), used))
struct StorageInfo const StorageInfo = {
    "W25Q64JV_FK750M1_H750", /* Device name shown in STM32CubeProgrammer */
    NOR_FLASH,               /* Device type */
    0x90000000U,             /* Memory-Mapped XIP base address */
    0x00800000U,             /* Total capacity: 8 MB (64 Mbit) */
    0x00000100U,             /* Page size: 256 bytes */
    0xFFU,                   /* Erased memory value */
    {
        { 0x00000800U, 0x00001000U }, /* 2048 sectors x 4 KB = 8 MB */
        { 0x00000000U, 0x00000000U }  /* End of sector table */
    }
};
