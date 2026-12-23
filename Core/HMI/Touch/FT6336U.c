/**
  *******************************************************************************************
  * @file           : FT6336U.c
  * @brief          : Implementation of FocalTech FT6336U Capacitive Touch Controller Driver
  *******************************************************************************************
  */

#include "FT6336U.h"

#define FT6336U_COMM_TIMEOUT_MS                   (50U)

/* =======================================================================================
   LOW-LEVEL I2C COMMUNICATION PRIMITIVES (POWERED BY I2C_BUS)
   ======================================================================================= */

FT6336U_StatusTypeDef FT6336U_ReadRegister(FT6336U_HandleTypeDef *pTouch, uint8_t regAddr, uint8_t *pValue)
{
    if (pTouch == NULL || pTouch->init.pHI2c == NULL || pValue == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    HAL_StatusTypeDef halStatus = I2C_Bus_ReadRegister8(
        pTouch->init.pHI2c,
        (uint8_t)pTouch->init.devAddress,
        regAddr,
        pValue
    );

    return (halStatus == HAL_OK) ? FT6336U_OK : FT6336U_ERR_COMM;
}

FT6336U_StatusTypeDef FT6336U_ReadRegisters(FT6336U_HandleTypeDef *pTouch, uint8_t regAddr, uint8_t *pBuffer, uint16_t length)
{
    if (pTouch == NULL || pTouch->init.pHI2c == NULL || pBuffer == NULL || length == 0U)
    {
        return FT6336U_ERR_PARAM;
    }

    HAL_StatusTypeDef halStatus = I2C_Bus_ReadRegister_Timeout(
        pTouch->init.pHI2c,
        (uint8_t)pTouch->init.devAddress,
        regAddr,
        pBuffer,
        length,
        FT6336U_COMM_TIMEOUT_MS
    );

    return (halStatus == HAL_OK) ? FT6336U_OK : FT6336U_ERR_COMM;
}

FT6336U_StatusTypeDef FT6336U_WriteRegister(FT6336U_HandleTypeDef *pTouch, uint8_t regAddr, uint8_t value)
{
    if (pTouch == NULL || pTouch->init.pHI2c == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    HAL_StatusTypeDef halStatus = I2C_Bus_WriteRegister8(
        pTouch->init.pHI2c,
        (uint8_t)pTouch->init.devAddress,
        regAddr,
        value
    );

    return (halStatus == HAL_OK) ? FT6336U_OK : FT6336U_ERR_COMM;
}

/* =======================================================================================
   DEVICE INITIALIZATION AND CONTROL FUNCTIONS
   ======================================================================================= */

FT6336U_StatusTypeDef FT6336U_Reset(FT6336U_HandleTypeDef *pTouch)
{
    if (pTouch == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    if (pTouch->init.pins.rstPort != NULL)
    {
        HAL_GPIO_WritePin(pTouch->init.pins.rstPort, pTouch->init.pins.rstPin, GPIO_PIN_RESET);
        HAL_Delay(20U);
        HAL_GPIO_WritePin(pTouch->init.pins.rstPort, pTouch->init.pins.rstPin, GPIO_PIN_SET);
        /* FocalTech FT6336U datasheet: tiempo de arranque del MCU interno tras RST <= 300 ms */
        HAL_Delay(300U);
    }

    return FT6336U_OK;
}

FT6336U_StatusTypeDef FT6336U_ReadChipID(FT6336U_HandleTypeDef *pTouch, uint8_t *pChipId)
{
    if (pTouch == NULL || pChipId == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    return FT6336U_ReadRegister(pTouch, FT6336U_REG_CIPHER, pChipId);
}

FT6336U_StatusTypeDef FT6336U_Init(FT6336U_HandleTypeDef *pTouch, const FT6336U_InitTypeDef *pConfig)
{
    if (pTouch == NULL || pConfig == NULL || pConfig->pHI2c == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    pTouch->init          = *pConfig;
    pTouch->isInitialized = false;
    pTouch->chipId        = 0U;
    pTouch->firmId        = 0U;
    pTouch->vendorId      = 0U;

    if (pTouch->init.devAddress == 0U)
    {
        pTouch->init.devAddress = FT6336U_I2C_DEFAULT_ADDR;
    }

    /* 1. Hardware reset pulse (300 ms boot wait per FocalTech datasheet) */
    FT6336U_Reset(pTouch);

    /* 2. Verify controller is awake and read Chip ID (0xA3) before writing config registers */
    uint8_t chipId = 0U;
    FT6336U_StatusTypeDef status = FT6336U_ReadChipID(pTouch, &chipId);
    if (status != FT6336U_OK || chipId == 0x00U || chipId == 0xFFU)
    {
        HAL_Delay(100U);
        status = FT6336U_ReadChipID(pTouch, &chipId);
        if (status != FT6336U_OK)
        {
            return status;
        }
    }

    pTouch->chipId = chipId;

    /* 3. Read diagnostic registers: Firmware Version (0xA6) and Vendor ID (0xA8) */
    (void)FT6336U_ReadRegister(pTouch, FT6336U_REG_FIRMID, &pTouch->firmId);
    (void)FT6336U_ReadRegister(pTouch, FT6336U_REG_FOCALTECH_ID, &pTouch->vendorId);

    /* 4. Configure operating mode and scan parameters */
    status = FT6336U_SetDevMode(pTouch, FT6336U_DEV_MODE_WORKING);
    if (status != FT6336U_OK)
    {
        return status;
    }

    status = FT6336U_SetPowerMode(pTouch, FT6336U_PWR_ACTIVE);
    if (status != FT6336U_OK)
    {
        return status;
    }

    status = FT6336U_SetThreshold(pTouch, FT6336U_TH_GROUP_DEFAULT);
    if (status != FT6336U_OK)
    {
        return status;
    }

    status = FT6336U_SetActivePeriod(pTouch, FT6336U_PERIODACTIVE_DEFAULT);
    if (status != FT6336U_OK)
    {
        return status;
    }

    status = FT6336U_SetInterruptMode(pTouch, FT6336U_INT_POLLING);
    if (status != FT6336U_OK)
    {
        return status;
    }

    pTouch->isInitialized = true;

    return FT6336U_OK;
}

FT6336U_StatusTypeDef FT6336U_ReadTouch(FT6336U_HandleTypeDef *pTouch, FT6336U_TouchData_HandleTypeDef *pTouchData)
{
    if (pTouch == NULL || pTouchData == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    pTouchData->touchCount = 0U;
    pTouchData->isPressed  = false;

    uint8_t raw[6] = {0};
    FT6336U_StatusTypeDef status = FT6336U_ReadRegisters(pTouch, FT6336U_REG_TD_STATUS, raw, 6U);
    if (status != FT6336U_OK)
    {
        return status;
    }

    uint8_t rawPoints = (raw[0] & FT6336U_TD_STATUS_Mask) >> FT6336U_TD_STATUS_Pos;
    if (rawPoints == 0U || rawPoints > FT6336U_MAX_TOUCH_POINTS)
    {
        return FT6336U_OK;
    }

    uint8_t event = (raw[1] & FT6336U_EVENT_FLAG_Mask) >> FT6336U_EVENT_FLAG_Pos;
    uint16_t x    = (uint16_t)((((uint16_t)(raw[1] & FT6336U_TOUCH_X_H_Mask) >> FT6336U_TOUCH_X_H_Pos) << 8U) |
                               ((uint16_t)(raw[2] & FT6336U_TOUCH_X_L_Mask)));
    uint8_t id    = (raw[3] & FT6336U_TOUCH_ID_Mask) >> FT6336U_TOUCH_ID_Pos;
    uint16_t y    = (uint16_t)((((uint16_t)(raw[3] & FT6336U_TOUCH_Y_H_Mask) >> FT6336U_TOUCH_Y_H_Pos) << 8U) |
                               ((uint16_t)(raw[4] & FT6336U_TOUCH_Y_L_Mask)));

    pTouchData->touchCount       = 1U;
    pTouchData->isPressed        = true;
    pTouchData->points[0].x      = x;
    pTouchData->points[0].y      = y;
    pTouchData->points[0].id     = id;
    pTouchData->points[0].event  = (FT6336U_EventFlag_TypeDef)event;
    pTouchData->points[0].weight = raw[5] & FT6336U_TOUCH_WEIGHT_Mask;
    pTouchData->points[0].area   = 0U;

    return FT6336U_OK;
}

FT6336U_StatusTypeDef FT6336U_GetGesture(FT6336U_HandleTypeDef *pTouch, FT6336U_Gesture_TypeDef *pGesture)
{
    if (pTouch == NULL || pGesture == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t rawGesture = 0U;
    FT6336U_StatusTypeDef status = FT6336U_ReadRegister(pTouch, FT6336U_REG_GEST_ID, &rawGesture);
    if (status == FT6336U_OK)
    {
        *pGesture = (FT6336U_Gesture_TypeDef)(rawGesture & FT6336U_GEST_ID_Mask);
    }

    return status;
}

FT6336U_StatusTypeDef FT6336U_SetDevMode(FT6336U_HandleTypeDef *pTouch, FT6336U_DevMode_TypeDef mode)
{
    if (pTouch == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t regVal = (uint8_t)((((uint32_t)mode) << FT6336U_DEV_MODE_Pos) & FT6336U_DEV_MODE_Mask);
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_DEV_MODE, regVal);
}

FT6336U_StatusTypeDef FT6336U_GetDevMode(FT6336U_HandleTypeDef *pTouch, FT6336U_DevMode_TypeDef *pMode)
{
    if (pTouch == NULL || pMode == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t rawVal = 0U;
    FT6336U_StatusTypeDef status = FT6336U_ReadRegister(pTouch, FT6336U_REG_DEV_MODE, &rawVal);
    if (status == FT6336U_OK)
    {
        *pMode = (FT6336U_DevMode_TypeDef)((rawVal & FT6336U_DEV_MODE_Mask) >> FT6336U_DEV_MODE_Pos);
    }

    return status;
}

FT6336U_StatusTypeDef FT6336U_SetPowerMode(FT6336U_HandleTypeDef *pTouch, FT6336U_PowerMode_TypeDef mode)
{
    if (pTouch == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t regVal = (uint8_t)((((uint32_t)mode) << FT6336U_PWR_MODE_Pos) & FT6336U_PWR_MODE_Mask);
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_PWR_MODE, regVal);
}

FT6336U_StatusTypeDef FT6336U_GetPowerMode(FT6336U_HandleTypeDef *pTouch, FT6336U_PowerMode_TypeDef *pMode)
{
    if (pTouch == NULL || pMode == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t rawVal = 0U;
    FT6336U_StatusTypeDef status = FT6336U_ReadRegister(pTouch, FT6336U_REG_PWR_MODE, &rawVal);
    if (status == FT6336U_OK)
    {
        *pMode = (FT6336U_PowerMode_TypeDef)rawVal;
    }

    return status;
}

FT6336U_StatusTypeDef FT6336U_SetThreshold(FT6336U_HandleTypeDef *pTouch, uint8_t threshold)
{
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_TH_GROUP, threshold);
}

FT6336U_StatusTypeDef FT6336U_GetThreshold(FT6336U_HandleTypeDef *pTouch, uint8_t *pThreshold)
{
    return FT6336U_ReadRegister(pTouch, FT6336U_REG_TH_GROUP, pThreshold);
}

FT6336U_StatusTypeDef FT6336U_SetActivePeriod(FT6336U_HandleTypeDef *pTouch, uint8_t periodMs)
{
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_PERIODACTIVE, periodMs);
}

FT6336U_StatusTypeDef FT6336U_GetActivePeriod(FT6336U_HandleTypeDef *pTouch, uint8_t *pPeriodMs)
{
    return FT6336U_ReadRegister(pTouch, FT6336U_REG_PERIODACTIVE, pPeriodMs);
}

FT6336U_StatusTypeDef FT6336U_SetMonitorPeriod(FT6336U_HandleTypeDef *pTouch, uint8_t periodMs)
{
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_PERIODMONITOR, periodMs);
}

FT6336U_StatusTypeDef FT6336U_GetMonitorPeriod(FT6336U_HandleTypeDef *pTouch, uint8_t *pPeriodMs)
{
    return FT6336U_ReadRegister(pTouch, FT6336U_REG_PERIODMONITOR, pPeriodMs);
}

FT6336U_StatusTypeDef FT6336U_SetTimeEnterMonitor(FT6336U_HandleTypeDef *pTouch, uint8_t seconds)
{
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_TIMEENTERMONITOR, seconds);
}

FT6336U_StatusTypeDef FT6336U_GetTimeEnterMonitor(FT6336U_HandleTypeDef *pTouch, uint8_t *pSeconds)
{
    return FT6336U_ReadRegister(pTouch, FT6336U_REG_TIMEENTERMONITOR, pSeconds);
}

FT6336U_StatusTypeDef FT6336U_SetInterruptMode(FT6336U_HandleTypeDef *pTouch, FT6336U_InterruptMode_TypeDef mode)
{
    if (pTouch == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t regVal = (uint8_t)((((uint32_t)mode) << FT6336U_G_MODE_Pos) & FT6336U_G_MODE_Mask);
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_G_MODE, regVal);
}

FT6336U_StatusTypeDef FT6336U_GetInterruptMode(FT6336U_HandleTypeDef *pTouch, FT6336U_InterruptMode_TypeDef *pMode)
{
    if (pTouch == NULL || pMode == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t rawVal = 0U;
    FT6336U_StatusTypeDef status = FT6336U_ReadRegister(pTouch, FT6336U_REG_G_MODE, &rawVal);
    if (status == FT6336U_OK)
    {
        *pMode = (FT6336U_InterruptMode_TypeDef)rawVal;
    }

    return status;
}

FT6336U_StatusTypeDef FT6336U_SetAutoMonitorMode(FT6336U_HandleTypeDef *pTouch, FT6336U_AutoMonitorMode_TypeDef mode)
{
    if (pTouch == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t regVal = (uint8_t)((((uint32_t)mode) << FT6336U_CTRL_AUTO_MONITOR_Pos) & FT6336U_CTRL_AUTO_MONITOR_Mask);
    return FT6336U_WriteRegister(pTouch, FT6336U_REG_CTRL, regVal);
}

FT6336U_StatusTypeDef FT6336U_GetAutoMonitorMode(FT6336U_HandleTypeDef *pTouch, FT6336U_AutoMonitorMode_TypeDef *pMode)
{
    if (pTouch == NULL || pMode == NULL)
    {
        return FT6336U_ERR_PARAM;
    }

    uint8_t rawVal = 0U;
    FT6336U_StatusTypeDef status = FT6336U_ReadRegister(pTouch, FT6336U_REG_CTRL, &rawVal);
    if (status == FT6336U_OK)
    {
        *pMode = (FT6336U_AutoMonitorMode_TypeDef)(rawVal & FT6336U_CTRL_AUTO_MONITOR_Mask);
    }

    return status;
}
