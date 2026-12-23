/**
  *******************************************************************************************
  * @file           : FT6336U.h
  * @brief          : Header file for FocalTech FT6336U Self-Capacitive Touch Panel Controller Driver
  *******************************************************************************************
  * @details
  * FT6336U Key Features:
  * - I2C standard/fast slave interface (7-bit canonical address 0x38 -> 0x70 HAL).
  * - Up to 2 simultaneous touch points reporting with X/Y coordinates, weight, and area.
  * - Built-in gesture detection engine: Move Up/Down/Left/Right, Zoom In/Out.
  * - Event tracking flags: Press Down, Lift Up, Contact, and No Event.
  * - Configurable report rate: Active mode (default 12 ms / ~83 Hz) and Monitor mode (40 ms / 25 Hz).
  * - Powered by the generic I2C_Bus abstraction layer with auto-recovery.
  *******************************************************************************************
  */

#ifndef FT6336U_H_
#define FT6336U_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "main.h"
#include "i2c_bus.h"

/* =======================================================================================
   DEVICE ADDRESS & BUS DEFINITIONS
   ======================================================================================= */
#define FT6336U_I2C_SLAVE_ADDR_7BIT               (0x38U)
#define FT6336U_I2C_DEFAULT_ADDR                  FT6336U_I2C_SLAVE_ADDR_7BIT
#define FT6336U_I2C_HAL_ADDR_8BIT                 (FT6336U_I2C_SLAVE_ADDR_7BIT << 1U)
#define FT6336U_TRIALS                            (3U)
#define FT6336U_MAX_TOUCH_POINTS                  (2U)

/* =======================================================================================
   DEVICE IDENTIFICATION CONSTANTS
   ======================================================================================= */
#define FT6336U_CHIP_ID_VALUE                     (0x64U) /* Expected Chip ID in CIPHER (0xA3) */
#define FT6336U_CHIP_ID_LEGACY                    (0x06U) /* Legacy silicon Chip ID */
#define FT6336U_FOCALTECH_ID_VALUE                (0x11U) /* Expected Panel/Vendor ID (0xA8) */
#define FT6336U_RELEASE_CODE_ID_VALUE             (0x01U) /* Default Release Code version (0xAF) */
#define FT6336U_TOUCH_ID_INVALID                  (0x0FU) /* Invalid touch ID indicator */

/* =======================================================================================
   REGISTER MAP
   ======================================================================================= */
#define FT6336U_REG_DEV_MODE                      (0x00U)
#define FT6336U_REG_GEST_ID                       (0x01U)
#define FT6336U_REG_TD_STATUS                     (0x02U)

/* Point 1 Registers */
#define FT6336U_REG_P1_XH                         (0x03U)
#define FT6336U_REG_P1_XL                         (0x04U)
#define FT6336U_REG_P1_YH                         (0x05U)
#define FT6336U_REG_P1_YL                         (0x06U)
#define FT6336U_REG_P1_WEIGHT                     (0x07U)
#define FT6336U_REG_P1_MISC                       (0x08U)

/* Point 2 Registers */
#define FT6336U_REG_P2_XH                         (0x09U)
#define FT6336U_REG_P2_XL                         (0x0AU)
#define FT6336U_REG_P2_YH                         (0x0BU)
#define FT6336U_REG_P2_YL                         (0x0CU)
#define FT6336U_REG_P2_WEIGHT                     (0x0DU)
#define FT6336U_REG_P2_MISC                       (0x0EU)

/* Configuration & Control Registers */
#define FT6336U_REG_TH_GROUP                      (0x80U)
#define FT6336U_REG_TH_DIFF                       (0x85U)
#define FT6336U_REG_CTRL                          (0x86U)
#define FT6336U_REG_TIMEENTERMONITOR              (0x87U)
#define FT6336U_REG_PERIODACTIVE                  (0x88U)
#define FT6336U_REG_PERIODMONITOR                 (0x89U)
#define FT6336U_REG_RADIAN_VALUE                  (0x91U)
#define FT6336U_REG_OFFSET_LEFT_RIGHT             (0x92U)
#define FT6336U_REG_OFFSET_UP_DOWN                (0x93U)
#define FT6336U_REG_DISTANCE_LEFT_RIGHT           (0x94U)
#define FT6336U_REG_DISTANCE_UP_DOWN              (0x95U)
#define FT6336U_REG_DISTANCE_ZOOM                 (0x96U)

/* Identification & Status Registers */
#define FT6336U_REG_LIB_VER_H                     (0xA1U)
#define FT6336U_REG_LIB_VER_L                     (0xA2U)
#define FT6336U_REG_CIPHER                        (0xA3U)
#define FT6336U_REG_G_MODE                        (0xA4U)
#define FT6336U_REG_PWR_MODE                      (0xA5U)
#define FT6336U_REG_FIRMID                        (0xA6U)
#define FT6336U_REG_FOCALTECH_ID                  (0xA8U)
#define FT6336U_REG_RELEASE_CODE_ID               (0xAFU)
#define FT6336U_REG_STATE                         (0xBCU)

/* =======================================================================================
   DEFAULT CONFIGURATION VALUES
   ======================================================================================= */
#define FT6336U_TH_GROUP_DEFAULT                  (22U)
#define FT6336U_PERIODACTIVE_DEFAULT              (12U)
#define FT6336U_PERIODMONITOR_DEFAULT             (40U)
#define FT6336U_TIMEENTERMONITOR_DEFAULT          (10U)
#define FT6336U_RADIAN_VALUE_DEFAULT              (10U)
#define FT6336U_OFFSET_LEFT_RIGHT_DEFAULT         (25U)
#define FT6336U_OFFSET_UP_DOWN_DEFAULT            (25U)
#define FT6336U_DISTANCE_LEFT_RIGHT_DEFAULT       (25U)
#define FT6336U_DISTANCE_UP_DOWN_DEFAULT          (25U)
#define FT6336U_DISTANCE_ZOOM_DEFAULT             (50U)

/* =======================================================================================
   BITFIELD DEFINITIONS
   ======================================================================================= */
#define FT6336U_DEV_MODE_Pos                      (4U)
#define FT6336U_DEV_MODE_Mask                     (0x7U << FT6336U_DEV_MODE_Pos)

#define FT6336U_GEST_ID_Pos                       (0U)
#define FT6336U_GEST_ID_Mask                      (0xFFU << FT6336U_GEST_ID_Pos)

#define FT6336U_TD_STATUS_Pos                     (0U)
#define FT6336U_TD_STATUS_Mask                    (0xFU << FT6336U_TD_STATUS_Pos)

#define FT6336U_EVENT_FLAG_Pos                    (6U)
#define FT6336U_EVENT_FLAG_Mask                   (0x3U << FT6336U_EVENT_FLAG_Pos)

#define FT6336U_TOUCH_X_H_Pos                     (0U)
#define FT6336U_TOUCH_X_H_Mask                    (0xFU << FT6336U_TOUCH_X_H_Pos)

#define FT6336U_TOUCH_X_L_Pos                     (0U)
#define FT6336U_TOUCH_X_L_Mask                    (0xFFU << FT6336U_TOUCH_X_L_Pos)

#define FT6336U_TOUCH_ID_Pos                      (4U)
#define FT6336U_TOUCH_ID_Mask                     (0xFU << FT6336U_TOUCH_ID_Pos)

#define FT6336U_TOUCH_Y_H_Pos                     (0U)
#define FT6336U_TOUCH_Y_H_Mask                    (0xFU << FT6336U_TOUCH_Y_H_Pos)

#define FT6336U_TOUCH_Y_L_Pos                     (0U)
#define FT6336U_TOUCH_Y_L_Mask                    (0xFFU << FT6336U_TOUCH_Y_L_Pos)

#define FT6336U_TOUCH_WEIGHT_Pos                  (0U)
#define FT6336U_TOUCH_WEIGHT_Mask                 (0xFFU << FT6336U_TOUCH_WEIGHT_Pos)

#define FT6336U_TOUCH_AREA_Pos                    (4U)
#define FT6336U_TOUCH_AREA_Mask                   (0xFU << FT6336U_TOUCH_AREA_Pos)

#define FT6336U_CTRL_AUTO_MONITOR_Pos             (0U)
#define FT6336U_CTRL_AUTO_MONITOR_Mask            (0x1U << FT6336U_CTRL_AUTO_MONITOR_Pos)

#define FT6336U_G_MODE_Pos                        (0U)
#define FT6336U_G_MODE_Mask                       (0xFFU << FT6336U_G_MODE_Pos)

#define FT6336U_PWR_MODE_Pos                      (0U)
#define FT6336U_PWR_MODE_Mask                     (0xFFU << FT6336U_PWR_MODE_Pos)

#define FT6336U_STATE_Pos                         (0U)
#define FT6336U_STATE_Mask                        (0xFFU << FT6336U_STATE_Pos)

/* =======================================================================================
   ENUMERATIONS
   ======================================================================================= */
typedef enum
{
    FT6336U_DEV_MODE_WORKING                      = 0x0U,
    FT6336U_DEV_MODE_FACTORY                      = 0x4U
} FT6336U_DevMode_TypeDef;

typedef enum
{
    FT6336U_GESTURE_NONE                          = 0x00U,
    FT6336U_GESTURE_MOVE_UP                       = 0x10U,
    FT6336U_GESTURE_MOVE_RIGHT                    = 0x14U,
    FT6336U_GESTURE_MOVE_DOWN                     = 0x18U,
    FT6336U_GESTURE_MOVE_LEFT                     = 0x1CU,
    FT6336U_GESTURE_ZOOM_IN                       = 0x48U,
    FT6336U_GESTURE_ZOOM_OUT                      = 0x49U
} FT6336U_Gesture_TypeDef;

typedef enum
{
    FT6336U_EVENT_PRESS_DOWN                      = 0x0U,
    FT6336U_EVENT_LIFT_UP                         = 0x1U,
    FT6336U_EVENT_CONTACT                         = 0x2U,
    FT6336U_EVENT_NO_EVENT                        = 0x3U
} FT6336U_EventFlag_TypeDef;

typedef enum
{
    FT6336U_AUTO_MONITOR_DISABLE                  = 0x0U,
    FT6336U_AUTO_MONITOR_ENABLE                   = 0x1U
} FT6336U_AutoMonitorMode_TypeDef;

typedef enum
{
    FT6336U_INT_POLLING                           = 0x00U,
    FT6336U_INT_TRIGGER                           = 0x01U
} FT6336U_InterruptMode_TypeDef;

typedef enum
{
    FT6336U_PWR_ACTIVE                            = 0x00U,
    FT6336U_PWR_MONITOR                           = 0x01U,
    FT6336U_PWR_STANDBY                           = 0x03U,
    FT6336U_PWR_HIBERNATE                         = 0x04U
} FT6336U_PowerMode_TypeDef;

typedef enum
{
    FT6336U_OK                                    = 0x00U,
    FT6336U_ERR_PARAM                             = 0x01U,
    FT6336U_ERR_COMM                              = 0x02U,
    FT6336U_ERR_DEV_ID                            = 0x03U
} FT6336U_StatusTypeDef;

/* =======================================================================================
   DRIVER DATA STRUCTURES
   ======================================================================================= */
typedef struct
{
    uint16_t                  x;
    uint16_t                  y;
    uint8_t                   weight;
    uint8_t                   area;
    uint8_t                   id;
    FT6336U_EventFlag_TypeDef event;
} FT6336U_TouchPoint_TypeDef;

typedef struct
{
    uint8_t                    touchCount;
    bool                       isPressed;
    FT6336U_TouchPoint_TypeDef points[FT6336U_MAX_TOUCH_POINTS];
} FT6336U_TouchData_HandleTypeDef;

typedef struct
{
    GPIO_TypeDef              *rstPort;
    uint16_t                   rstPin;
    GPIO_TypeDef              *intPort;
    uint16_t                   intPin;
} FT6336U_PinConfig_InitTypeDef;

typedef struct
{
    I2C_HandleTypeDef            *pHI2c;
    uint16_t                      devAddress;
    FT6336U_PinConfig_InitTypeDef pins;
} FT6336U_InitTypeDef;

typedef struct
{
    FT6336U_InitTypeDef init;
    uint8_t             chipId;
    uint8_t             firmId;
    uint8_t             vendorId;
    bool                isInitialized;
} FT6336U_HandleTypeDef;

/* =======================================================================================
   PUBLIC API FUNCTION PROTOTYPES
   ======================================================================================= */
FT6336U_StatusTypeDef FT6336U_ReadRegister(FT6336U_HandleTypeDef *pTouch, uint8_t regAddr, uint8_t *pValue);
FT6336U_StatusTypeDef FT6336U_ReadRegisters(FT6336U_HandleTypeDef *pTouch, uint8_t regAddr, uint8_t *pBuffer, uint16_t length);
FT6336U_StatusTypeDef FT6336U_WriteRegister(FT6336U_HandleTypeDef *pTouch, uint8_t regAddr, uint8_t value);

FT6336U_StatusTypeDef FT6336U_Init(FT6336U_HandleTypeDef *pTouch, const FT6336U_InitTypeDef *pConfig);
FT6336U_StatusTypeDef FT6336U_Reset(FT6336U_HandleTypeDef *pTouch);
FT6336U_StatusTypeDef FT6336U_ReadChipID(FT6336U_HandleTypeDef *pTouch, uint8_t *pChipId);
FT6336U_StatusTypeDef FT6336U_ReadTouch(FT6336U_HandleTypeDef *pTouch, FT6336U_TouchData_HandleTypeDef *pTouchData);
FT6336U_StatusTypeDef FT6336U_GetGesture(FT6336U_HandleTypeDef *pTouch, FT6336U_Gesture_TypeDef *pGesture);

FT6336U_StatusTypeDef FT6336U_SetDevMode(FT6336U_HandleTypeDef *pTouch, FT6336U_DevMode_TypeDef mode);
FT6336U_StatusTypeDef FT6336U_GetDevMode(FT6336U_HandleTypeDef *pTouch, FT6336U_DevMode_TypeDef *pMode);
FT6336U_StatusTypeDef FT6336U_SetPowerMode(FT6336U_HandleTypeDef *pTouch, FT6336U_PowerMode_TypeDef mode);
FT6336U_StatusTypeDef FT6336U_GetPowerMode(FT6336U_HandleTypeDef *pTouch, FT6336U_PowerMode_TypeDef *pMode);
FT6336U_StatusTypeDef FT6336U_SetThreshold(FT6336U_HandleTypeDef *pTouch, uint8_t threshold);
FT6336U_StatusTypeDef FT6336U_GetThreshold(FT6336U_HandleTypeDef *pTouch, uint8_t *pThreshold);
FT6336U_StatusTypeDef FT6336U_SetActivePeriod(FT6336U_HandleTypeDef *pTouch, uint8_t periodMs);
FT6336U_StatusTypeDef FT6336U_GetActivePeriod(FT6336U_HandleTypeDef *pTouch, uint8_t *pPeriodMs);
FT6336U_StatusTypeDef FT6336U_SetMonitorPeriod(FT6336U_HandleTypeDef *pTouch, uint8_t periodMs);
FT6336U_StatusTypeDef FT6336U_GetMonitorPeriod(FT6336U_HandleTypeDef *pTouch, uint8_t *pPeriodMs);
FT6336U_StatusTypeDef FT6336U_SetTimeEnterMonitor(FT6336U_HandleTypeDef *pTouch, uint8_t seconds);
FT6336U_StatusTypeDef FT6336U_GetTimeEnterMonitor(FT6336U_HandleTypeDef *pTouch, uint8_t *pSeconds);
FT6336U_StatusTypeDef FT6336U_SetInterruptMode(FT6336U_HandleTypeDef *pTouch, FT6336U_InterruptMode_TypeDef mode);
FT6336U_StatusTypeDef FT6336U_GetInterruptMode(FT6336U_HandleTypeDef *pTouch, FT6336U_InterruptMode_TypeDef *pMode);
FT6336U_StatusTypeDef FT6336U_SetAutoMonitorMode(FT6336U_HandleTypeDef *pTouch, FT6336U_AutoMonitorMode_TypeDef mode);
FT6336U_StatusTypeDef FT6336U_GetAutoMonitorMode(FT6336U_HandleTypeDef *pTouch, FT6336U_AutoMonitorMode_TypeDef *pMode);

#ifdef __cplusplus
}
#endif

#endif /* FT6336U_H_ */
