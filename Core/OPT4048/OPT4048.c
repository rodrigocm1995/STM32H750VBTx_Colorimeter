/**
  *******************************************************************************************
  * @file           : OPT4048.c
  * @brief          : OPT4048 High-Speed High-Precision Tristimulus XYZ Color Sensor Driver Implementation
  *******************************************************************************************
  */

#include "OPT4048.h"
#include "i2c_bus.h"
#include <math.h>
#include <string.h>

/* =======================================================================================
   DEFAULT FACTORY CALIBRATION MATRIX (TEXAS INSTRUMENTS DATASHEET SECTION 9.2.4)
   ======================================================================================= */

/**
  * @brief Factory default 4x4 tristimulus and illuminance transformation matrix.
  * @note
  * Dimensions: [4 channels (rows)] x [X, Y, Z, Lux (columns)]
  * - Col 0: X tristimulus coefficients
  * - Col 1: Y tristimulus coefficients (photopic luminance)
  * - Col 2: Z tristimulus coefficients
  * - Col 3: Lux illuminance coefficients (Channel 1 scaled by 0.00215)
  */
static const double defaultCieMatrix[4][4] = {
    { 0.000234892992, -0.0000189652390,  0.0000120811684, 0.00000 },
    { 0.0000407467441, 0.0001989582020, -0.0000158848115, 0.00215 },
    { 0.0000928619404, -0.0000169739553,  0.0006740215200, 0.00000 },
    { 0.0000000000000, 0.0000000000000,  0.0000000000000, 0.00000 }
};

/* =======================================================================================
   INTERNAL HARDWARE ADAPTATION LAYER (I2C REGISTER WRAPPERS)
   ======================================================================================= */

/**
  * @brief  Write a 16-bit register value to the OPT4048 sensor via I2C in Big-Endian format.
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @param  registerAddress Target register address on the OPT4048.
  * @param  value 16-bit value to write.
  * @retval Sensor status (Sensor_StatusTypeDef).
  */
static inline Sensor_StatusTypeDef OPT4048_WriteRegister16(OPT4048_HandleTypeDef *opt4048, uint8_t registerAddress, uint16_t value)
{
    if (opt4048 == NULL || opt4048->hi2c == NULL)
    {
        return SENSOR_ERR_PARAM;
    }
    return Sensor_MapHalStatus(I2C_Bus_WriteRegister16_BE(opt4048->hi2c, opt4048->_devAddress, registerAddress, value));
}

/**
  * @brief  Read a 16-bit register value from the OPT4048 sensor via I2C in Big-Endian format.
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @param  registerAddress Target register address on the OPT4048.
  * @param  value Pointer to store the read 16-bit value.
  * @retval Sensor status (Sensor_StatusTypeDef).
  */
static inline Sensor_StatusTypeDef OPT4048_ReadRegister16(OPT4048_HandleTypeDef *opt4048, uint8_t registerAddress, uint16_t *value)
{
    if (opt4048 == NULL || opt4048->hi2c == NULL || value == NULL)
    {
        return SENSOR_ERR_PARAM;
    }
    return Sensor_MapHalStatus(I2C_Bus_ReadRegister16_BE(opt4048->hi2c, opt4048->_devAddress, registerAddress, value));
}

/**
  * @brief  Read a contiguous block of bytes from the OPT4048 sensor using I2C burst mode.
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @param  startReg Starting register address.
  * @param  pData Pointer to destination buffer.
  * @param  length Number of bytes to read.
  * @retval Sensor status (Sensor_StatusTypeDef).
  */
static inline Sensor_StatusTypeDef OPT4048_ReadBurstData(OPT4048_HandleTypeDef *opt4048, uint8_t startReg, uint8_t *pData, uint16_t length)
{
    if (opt4048 == NULL || opt4048->hi2c == NULL || pData == NULL)
    {
        return SENSOR_ERR_PARAM;
    }
    return Sensor_MapHalStatus(I2C_Bus_ReadRegister(opt4048->hi2c, opt4048->_devAddress, startReg, pData, length));
}

/* =======================================================================================
   INTERNAL MATHEMATICAL & INTEGRITY HELPERS
   ======================================================================================= */

/**
  * @brief  Calculate the expected 4-bit CRC for a channel measurement.
  * @details Computes a 4-bit parity checksum from 20-bit mantissa, 4-bit exponent, and 4-bit counter
  *          according to the TI OPT4048 datasheet specification using GCC __builtin_popcount.
  * @param  exp 4-bit exponent value.
  * @param  mantissa 20-bit mantissa value.
  * @param  count 4-bit sample counter value.
  * @retval 4-bit calculated CRC checksum.
  */
static inline uint8_t OPT4048_CalculateCRC(uint8_t exp, uint32_t mantissa, uint8_t count)
{
    uint32_t pop_all = (uint32_t)__builtin_popcount(mantissa) +
                       (uint32_t)__builtin_popcount((uint32_t)exp) +
                       (uint32_t)__builtin_popcount((uint32_t)count);
    uint8_t crc = (uint8_t)(pop_all % 2U);

    uint32_t pop_1 = (uint32_t)__builtin_popcount(mantissa & 0xAAAAAU) +
                     (uint32_t)__builtin_popcount((uint32_t)exp & 0xAU) +
                     (uint32_t)__builtin_popcount((uint32_t)count & 0xAU);
    crc |= (uint8_t)(((pop_1 % 2U) << 1));

    uint32_t pop_2 = (uint32_t)__builtin_popcount(mantissa & 0x88888U) +
                     (uint32_t)__builtin_popcount((uint32_t)exp & 0x8U) +
                     (uint32_t)__builtin_popcount((uint32_t)count & 0x8U);
    crc |= (uint8_t)(((pop_2 % 2U) << 2));

    uint32_t pop_3 = (uint32_t)__builtin_popcount(mantissa & 0x80808U);
    crc |= (uint8_t)(((pop_3 % 2U) << 3));

    return crc;
}

/**
  * @brief  Calculate Correlated Color Temperature (CCT) from CIE 1931 (x, y) coordinates.
  * @details Implements the McCamy cubic polynomial approximation with the TI datasheet
  *          calibrated leading constant (437).
  * @param  x CIE 1931 x chromaticity coordinate.
  * @param  y CIE 1931 y chromaticity coordinate.
  * @retval CCT in Kelvin, or 0.0 if calculation is degenerate.
  */
static inline double OPT4048_CalculateCCT(double x, double y)
{
    /* McCamy's approximation is valid for near-Planckian sources (1,000 K to 25,000 K).
     * For saturated chromaticities near the epicenter singularity (y -> 0.1858),
     * the cubic polynomial diverges and produces meaningless values. */
    double denom = 0.1858 - y;
    if (fabs(denom) < 0.01)
    {
        return 0.0;
    }

    double n = (x - 0.3320) / denom;
    if (n < -5.0 || n > 5.0)
    {
        return 0.0;
    }

    double n2 = n * n;
    double n3 = n2 * n;

    double cct = 437.0 * n3 + 3601.0 * n2 + 6861.0 * n + 5517.0;
    if (cct < 1000.0 || cct > 25000.0)
    {
        return 0.0;
    }
    return cct;
}

/* =======================================================================================
   INITIALIZATION & DEVICE CONTROL
   ======================================================================================= */

/**
  * @brief  Initialize the OPT4048 sensor handle and configure standard operating defaults.
  * @details Verifies the hardware Device ID (0x0821) and configures the sensor in two
  *          consolidated 16-bit I2C transactions (Fault Count: 2, Active High INT, Latched mode,
  *          Continuous mode, 50 ms conversion time per channel, Automatic full-scale range,
  *          and I2C burst mode enabled).
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @param  i2c Pointer to HAL I2C handle.
  * @param  devAddress 7-bit physical I2C device address (default 0x44).
  * @retval Sensor status (Sensor_StatusTypeDef).
  *         @retval SENSOR_OK: Initialization and ID verification succeeded.
  *         @retval SENSOR_ERR_PARAM: Null pointer passed as argument.
  *         @retval SENSOR_ERR_COMM: Bus communication error.
  *         @retval SENSOR_ERR_DEV_ID: Device ID mismatch (sensor not detected).
  */
Sensor_StatusTypeDef OPT4048_Init(OPT4048_HandleTypeDef *opt4048, I2C_HandleTypeDef *i2c, uint8_t devAddress)
{
    if (opt4048 == NULL || i2c == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    opt4048->hi2c        = i2c;
    opt4048->_devAddress = devAddress;
    opt4048->_range      = OPT4048_RANGE_AUTO;
    opt4048->_convTime   = OPT4048_CONV_TIME_50_MS;
    opt4048->_mode       = OPT4048_MODE_CONTINUOUS;
    opt4048->_lastCounter = 0;
    opt4048->_srgbMode   = OPT4048_SRGB_MODE_CHROMATICITY;
    opt4048->_whiteRefY  = 100.0;

    memset(&opt4048->_lastData, 0, sizeof(OPT4048_ColorData_TypeDef));
    OPT4048_ResetCalibrationMatrix(opt4048);

    /* 1. Device ID verification */
    uint16_t deviceId = 0;
    Sensor_StatusTypeDef status = OPT4048_GetDeviceID(opt4048, &deviceId);
    if (status != SENSOR_OK)
    {
        return status;
    }

    if (deviceId != OPT4048_DEVICE_ID_VALUE)
    {
        return SENSOR_ERR_DEV_ID;
    }

    /* 2. Configure CONFIGURATION register (0x0A) in a single consolidated write:
          - FAULT_COUNT: 2 consecutive faults (0x1)
          - INT_POL: Active High (0x1)
          - LATCH: Latched window style (0x1)
          - OPERATING_MODE: Continuous (0x3)
          - CONVERSION_TIME: 50 ms (0x7)
          - RANGE: Automatic full-scale (0xC)
          - QWAKE: Disabled (0x0)
    */
    uint16_t config = 0;
    config |= ((uint16_t)OPT4048_FAULT_COUNT_2          << OPT4048_FAULT_COUNT_Pos)    & OPT4048_FAULT_COUNT_Mask;
    config |= ((uint16_t)OPT4048_ALERT_POL_ACTIVE_HIGH  << OPT4048_INT_POL_Pos)        & OPT4048_INT_POL_Mask;
    config |= ((uint16_t)OPT4048_LATCH_WINDOW            << OPT4048_LATCH_Pos)          & OPT4048_LATCH_Mask;
    config |= ((uint16_t)OPT4048_MODE_CONTINUOUS         << OPT4048_OPERATING_MODE_Pos) & OPT4048_OPERATING_MODE_Mask;
    config |= ((uint16_t)OPT4048_CONV_TIME_50_MS         << OPT4048_CONVERSION_TIME_Pos)& OPT4048_CONVERSION_TIME_Mask;
    config |= ((uint16_t)OPT4048_RANGE_AUTO              << OPT4048_RANGE_Pos)          & OPT4048_RANGE_Mask;

    status = OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, config);
    if (status != SENSOR_OK)
    {
        return status;
    }

    /* 3. Configure CONFIGURATION_1 register (0x0B) in a single consolidated write:
          - I2C_BURST: Enabled (0x1)
          - INT_CFG: Data ready after all 4 channels complete (0x2)
          - INT_DIR: Output (0x1)
          - THRESHOLD_CH_SEL: Channel 1 (Y / Photopic green) (0x1)
          - Bits 15:7: Default factory reserved value (128 << 7 = 0x4000)
    */
    uint16_t config1 = (128U << OPT4048_RESERVED_128_Pos) & OPT4048_RESERVED_128_Mask;
    config1 |= ((uint16_t)OPT4048_I2C_BURST_ENABLED               << OPT4048_I2C_BURST_Pos)        & OPT4048_I2C_BURST_Mask;
    config1 |= ((uint16_t)OPT4048_INT_CFG_DATA_READY_ALL_CHANNELS << OPT4048_INT_CFG_Pos)          & OPT4048_INT_CFG_Mask;
    config1 |= ((uint16_t)OPT4048_INT_DIR_OUTPUT                  << OPT4048_INT_DIR_Pos)          & OPT4048_INT_DIR_Mask;
    config1 |= ((uint16_t)OPT4048_THRESHOLD_CH_1                  << OPT4048_THRESHOLD_CH_SEL_Pos) & OPT4048_THRESHOLD_CH_SEL_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, config1);
}

/**
  * @brief  Reset the OPT4048 sensor configuration to power-on default registers.
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @retval Sensor status (Sensor_StatusTypeDef).
  */
Sensor_StatusTypeDef OPT4048_ResetDevice(OPT4048_HandleTypeDef *opt4048)
{
    if (opt4048 == NULL || opt4048->hi2c == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    /* Power-on default of CONFIGURATION register (0x0A): 0x32C8
     * (QWAKE=0, RANGE=AUTO [0xC], CONV_TIME=800 ms [0xB], MODE=SHUTDOWN [0x0],
     *  LATCH=WINDOW [1], INT_POL=ACTIVE_LOW [0], FAULT_COUNT=1 [0x0]) */
    uint16_t defaultConfig =
        (((uint16_t)OPT4048_RANGE_AUTO       << OPT4048_RANGE_Pos)           & OPT4048_RANGE_Mask)           |
        (((uint16_t)OPT4048_CONV_TIME_800_MS << OPT4048_CONVERSION_TIME_Pos) & OPT4048_CONVERSION_TIME_Mask) |
        (((uint16_t)OPT4048_MODE_SHUTDOWN    << OPT4048_OPERATING_MODE_Pos)  & OPT4048_OPERATING_MODE_Mask)  |
        (((uint16_t)OPT4048_LATCH_WINDOW     << OPT4048_LATCH_Pos)           & OPT4048_LATCH_Mask);
    Sensor_StatusTypeDef status = OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, defaultConfig);
    if (status != SENSOR_OK)
    {
        return status;
    }

    /* Power-on default of CONFIGURATION_1 register is 0x4000 (128 in bits 15:7) */
    uint16_t defaultConfig1 = (128U << OPT4048_RESERVED_128_Pos);
    status = OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, defaultConfig1);
    if (status != SENSOR_OK)
    {
        return status;
    }

    opt4048->_range = OPT4048_RANGE_AUTO;
    opt4048->_convTime = OPT4048_CONV_TIME_800_MS;
    opt4048->_mode = OPT4048_MODE_SHUTDOWN;
    return SENSOR_OK;
}

/* =======================================================================================
   REGISTER ACCESS FUNCTIONS
   ======================================================================================= */

/**
  * @brief  Retrieve the 16-bit Device ID register value (0x11).
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @param  value Pointer to store the read 16-bit Device ID (expected 0x0821).
  * @retval Sensor status (Sensor_StatusTypeDef).
  */
Sensor_StatusTypeDef OPT4048_GetDeviceID(OPT4048_HandleTypeDef *opt4048, uint16_t *value)
{
    return OPT4048_ReadRegister16(opt4048, OPT4048_REG_DEVICE_ID, value);
}

Sensor_StatusTypeDef OPT4048_GetConfigurationReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value)
{
    return OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, value);
}

Sensor_StatusTypeDef OPT4048_SetConfigurationReg(OPT4048_HandleTypeDef *opt4048, uint16_t value)
{
    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, value);
}

Sensor_StatusTypeDef OPT4048_GetConfiguration1Reg(OPT4048_HandleTypeDef *opt4048, uint16_t *value)
{
    return OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, value);
}

Sensor_StatusTypeDef OPT4048_SetConfiguration1Reg(OPT4048_HandleTypeDef *opt4048, uint16_t value)
{
    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, value);
}

Sensor_StatusTypeDef OPT4048_GetMaskEnableReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value)
{
    return OPT4048_ReadRegister16(opt4048, OPT4048_REG_MASK_ENABLE, value);
}

Sensor_StatusTypeDef OPT4048_SetMaskEnableReg(OPT4048_HandleTypeDef *opt4048, uint16_t value)
{
    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_MASK_ENABLE, value);
}

Sensor_StatusTypeDef OPT4048_GetLowLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value)
{
    return OPT4048_ReadRegister16(opt4048, OPT4048_REG_THRESHOLD_LOW, value);
}

Sensor_StatusTypeDef OPT4048_SetLowLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t value)
{
    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_THRESHOLD_LOW, value);
}

Sensor_StatusTypeDef OPT4048_GetHighLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value)
{
    return OPT4048_ReadRegister16(opt4048, OPT4048_REG_THRESHOLD_HIGH, value);
}

Sensor_StatusTypeDef OPT4048_SetHighLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t value)
{
    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_THRESHOLD_HIGH, value);
}

/* =======================================================================================
   CONFIGURATION SETTERS
   ======================================================================================= */

Sensor_StatusTypeDef OPT4048_SetFaultCount(OPT4048_HandleTypeDef *opt4048, OPT4048_FaultCount_TypeDef faultCount)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_FAULT_COUNT_Mask;
    regValue |= ((uint16_t)faultCount << OPT4048_FAULT_COUNT_Pos) & OPT4048_FAULT_COUNT_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, regValue);
}

Sensor_StatusTypeDef OPT4048_SetAlertPinPolarity(OPT4048_HandleTypeDef *opt4048, OPT4048_AlertPinPol_TypeDef polarity)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_INT_POL_Mask;
    regValue |= ((uint16_t)polarity << OPT4048_INT_POL_Pos) & OPT4048_INT_POL_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, regValue);
}

Sensor_StatusTypeDef OPT4048_SetLatchMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Latch_TypeDef latchMode)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_LATCH_Mask;
    regValue |= ((uint16_t)latchMode << OPT4048_LATCH_Pos) & OPT4048_LATCH_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, regValue);
}

Sensor_StatusTypeDef OPT4048_SetMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Mode_TypeDef mode)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_OPERATING_MODE_Mask;
    regValue |= ((uint16_t)mode << OPT4048_OPERATING_MODE_Pos) & OPT4048_OPERATING_MODE_Mask;

    status = OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, regValue);
    if (status == SENSOR_OK)
    {
        opt4048->_mode = mode;
    }
    return status;
}

Sensor_StatusTypeDef OPT4048_SetConvTime(OPT4048_HandleTypeDef *opt4048, OPT4048_ConvTime_TypeDef convTime)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_CONVERSION_TIME_Mask;
    regValue |= ((uint16_t)convTime << OPT4048_CONVERSION_TIME_Pos) & OPT4048_CONVERSION_TIME_Mask;

    status = OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, regValue);
    if (status == SENSOR_OK)
    {
        opt4048->_convTime = convTime;
    }
    return status;
}

Sensor_StatusTypeDef OPT4048_SetRange(OPT4048_HandleTypeDef *opt4048, OPT4048_Range_TypeDef range)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_RANGE_Mask;
    regValue |= ((uint16_t)range << OPT4048_RANGE_Pos) & OPT4048_RANGE_Mask;

    status = OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, regValue);
    if (status == SENSOR_OK)
    {
        opt4048->_range = range;
    }
    return status;
}

Sensor_StatusTypeDef OPT4048_SetQuickWake(OPT4048_HandleTypeDef *opt4048, OPT4048_QuickWake_TypeDef quickWake)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_QWAKE_Mask;
    regValue |= ((uint16_t)quickWake << OPT4048_QWAKE_Pos) & OPT4048_QWAKE_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION, regValue);
}

Sensor_StatusTypeDef OPT4048_SetI2CBurst(OPT4048_HandleTypeDef *opt4048, OPT4048_I2CBurst_TypeDef burstMode)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_I2C_BURST_Mask;
    regValue |= ((uint16_t)burstMode << OPT4048_I2C_BURST_Pos) & OPT4048_I2C_BURST_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, regValue);
}

Sensor_StatusTypeDef OPT4048_SetIntConfig(OPT4048_HandleTypeDef *opt4048, OPT4048_IntCfg_TypeDef intCfg)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_INT_CFG_Mask;
    regValue |= ((uint16_t)intCfg << OPT4048_INT_CFG_Pos) & OPT4048_INT_CFG_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, regValue);
}

Sensor_StatusTypeDef OPT4048_SetIntDirection(OPT4048_HandleTypeDef *opt4048, OPT4048_IntDir_TypeDef intDir)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_INT_DIR_Mask;
    regValue |= ((uint16_t)intDir << OPT4048_INT_DIR_Pos) & OPT4048_INT_DIR_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, regValue);
}

Sensor_StatusTypeDef OPT4048_SetThresholdChannel(OPT4048_HandleTypeDef *opt4048, OPT4048_ChThreshold_TypeDef chSelect)
{
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    regValue &= ~OPT4048_THRESHOLD_CH_SEL_Mask;
    regValue |= ((uint16_t)chSelect << OPT4048_THRESHOLD_CH_SEL_Pos) & OPT4048_THRESHOLD_CH_SEL_Mask;

    return OPT4048_WriteRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, regValue);
}

/* =======================================================================================
   CONFIGURATION GETTERS
   ======================================================================================= */

Sensor_StatusTypeDef OPT4048_GetFaultCount(OPT4048_HandleTypeDef *opt4048, OPT4048_FaultCount_TypeDef *faultCount)
{
    if (faultCount == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    *faultCount = (OPT4048_FaultCount_TypeDef)((regValue & OPT4048_FAULT_COUNT_Mask) >> OPT4048_FAULT_COUNT_Pos);
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetAlertPinPolarity(OPT4048_HandleTypeDef *opt4048, OPT4048_AlertPinPol_TypeDef *polarity)
{
    if (polarity == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    *polarity = (OPT4048_AlertPinPol_TypeDef)((regValue & OPT4048_INT_POL_Mask) >> OPT4048_INT_POL_Pos);
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetLatchMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Latch_TypeDef *latchMode)
{
    if (latchMode == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    *latchMode = (OPT4048_Latch_TypeDef)((regValue & OPT4048_LATCH_Mask) >> OPT4048_LATCH_Pos);
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Mode_TypeDef *mode)
{
    if (mode == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    *mode = (OPT4048_Mode_TypeDef)((regValue & OPT4048_OPERATING_MODE_Mask) >> OPT4048_OPERATING_MODE_Pos);
    opt4048->_mode = *mode;
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetConvTime(OPT4048_HandleTypeDef *opt4048, OPT4048_ConvTime_TypeDef *convTime)
{
    if (convTime == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    *convTime = (OPT4048_ConvTime_TypeDef)((regValue & OPT4048_CONVERSION_TIME_Mask) >> OPT4048_CONVERSION_TIME_Pos);
    opt4048->_convTime = *convTime;
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetRange(OPT4048_HandleTypeDef *opt4048, OPT4048_Range_TypeDef *range)
{
    if (range == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    *range = (OPT4048_Range_TypeDef)((regValue & OPT4048_RANGE_Mask) >> OPT4048_RANGE_Pos);
    opt4048->_range = *range;
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetQuickWake(OPT4048_HandleTypeDef *opt4048, OPT4048_QuickWake_TypeDef *quickWake)
{
    if (quickWake == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &regValue);
    if (status != SENSOR_OK) return status;

    *quickWake = (OPT4048_QuickWake_TypeDef)((regValue & OPT4048_QWAKE_Mask) >> OPT4048_QWAKE_Pos);
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetI2CBurst(OPT4048_HandleTypeDef *opt4048, OPT4048_I2CBurst_TypeDef *burstMode)
{
    if (burstMode == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    *burstMode = (OPT4048_I2CBurst_TypeDef)((regValue & OPT4048_I2C_BURST_Mask) >> OPT4048_I2C_BURST_Pos);
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetIntConfig(OPT4048_HandleTypeDef *opt4048, OPT4048_IntCfg_TypeDef *intCfg)
{
    if (intCfg == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    *intCfg = (OPT4048_IntCfg_TypeDef)((regValue & OPT4048_INT_CFG_Mask) >> OPT4048_INT_CFG_Pos);
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetIntDirection(OPT4048_HandleTypeDef *opt4048, OPT4048_IntDir_TypeDef *intDir)
{
    if (intDir == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    *intDir = (OPT4048_IntDir_TypeDef)((regValue & OPT4048_INT_DIR_Mask) >> OPT4048_INT_DIR_Pos);
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetThresholdChannel(OPT4048_HandleTypeDef *opt4048, OPT4048_ChThreshold_TypeDef *chSelect)
{
    if (chSelect == NULL) return SENSOR_ERR_PARAM;
    uint16_t regValue = 0;
    Sensor_StatusTypeDef status = OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION_1, &regValue);
    if (status != SENSOR_OK) return status;

    *chSelect = (OPT4048_ChThreshold_TypeDef)((regValue & OPT4048_THRESHOLD_CH_SEL_Mask) >> OPT4048_THRESHOLD_CH_SEL_Pos);
    return SENSOR_OK;
}

/* =======================================================================================
   FLAG & STATUS CHECKS
   ======================================================================================= */

bool OPT4048_IsConversionReady(OPT4048_HandleTypeDef *opt4048)
{
    uint16_t regValue = 0;
    if (OPT4048_ReadRegister16(opt4048, OPT4048_REG_MASK_ENABLE, &regValue) != SENSOR_OK)
    {
        return false;
    }

    if ((regValue & OPT4048_CONVERSION_READY_FLAG_Mask) != 0U)
    {
        /*
         * Según el datasheet del TI OPT4048 (Sección Register Map, Registro 0x0C):
         * El bit CONVERSION_READY_FLAG se limpia (vuelve a 0) leyendo el registro 0x0A (CONFIGURATION).
         * Leer 0x0A aquí resetea la bandera para que solo vuelva a activarse en la siguiente conversión completa.
         */
        uint16_t dummyConfig = 0;
        OPT4048_ReadRegister16(opt4048, OPT4048_REG_CONFIGURATION, &dummyConfig);
        return true;
    }

    return false;
}

bool OPT4048_IsOverloadFlagSet(OPT4048_HandleTypeDef *opt4048)
{
    uint16_t regValue = 0;
    if (OPT4048_ReadRegister16(opt4048, OPT4048_REG_MASK_ENABLE, &regValue) != SENSOR_OK)
    {
        return false;
    }
    return ((regValue & OPT4048_OVERLOAD_FLAG_Mask) != 0U);
}

bool OPT4048_IsHighLimitFlagSet(OPT4048_HandleTypeDef *opt4048)
{
    uint16_t regValue = 0;
    if (OPT4048_ReadRegister16(opt4048, OPT4048_REG_MASK_ENABLE, &regValue) != SENSOR_OK)
    {
        return false;
    }
    return ((regValue & OPT4048_FLAG_H_Mask) != 0U);
}

bool OPT4048_IsLowLimitFlagSet(OPT4048_HandleTypeDef *opt4048)
{
    uint16_t regValue = 0;
    if (OPT4048_ReadRegister16(opt4048, OPT4048_REG_MASK_ENABLE, &regValue) != SENSOR_OK)
    {
        return false;
    }
    return ((regValue & OPT4048_FLAG_L_Mask) != 0U);
}

/* =======================================================================================
   MEASUREMENT & CALIBRATION FUNCTIONS
   ======================================================================================= */

/**
  * @brief  Read the 4 optical channels in a single burst, verify CRC and synchronization.
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @param  rawChannels Pointer to structure where raw and linearized channel data is stored.
  * @retval Sensor status (Sensor_StatusTypeDef).
  *         @retval SENSOR_OK: 4 channels read, hardware CRC verified, synchronization intact.
  *         @retval SENSOR_ERR_PARAM: Null pointer passed.
  *         @retval SENSOR_ERR_COMM: I2C transmission error or CRC integrity failure.
  *         @retval SENSOR_ERR_BUSY: Channel rolling sample counters desynchronized.
  */
Sensor_StatusTypeDef OPT4048_ReadRawChannels(OPT4048_HandleTypeDef *opt4048, OPT4048_RawChannels_TypeDef *rawChannels)
{
    if (opt4048 == NULL || opt4048->hi2c == NULL || rawChannels == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    uint8_t buffer[16] = {0}; // 16 bytes: 4 channels x 4 bytes/channel

    /* Sequential burst read of 16 bytes starting at CH0_0 (0x00) through CH3_1 (0x07) */
    Sensor_StatusTypeDef status = OPT4048_ReadBurstData(opt4048, OPT4048_REG_CH0_0, buffer, sizeof(buffer));
    if (status != SENSOR_OK)
    {
        return status;
    }

    /* Decode registers, verify CRC, and calculate linearized ADC codes */
    for (uint8_t i = 0; i < OPT4048_NUMBER_OF_CHANNELS; i++)
    {
        uint16_t reg_msb = (uint16_t)((buffer[4 * i + 0] << 8) | buffer[4 * i + 1]);
        uint16_t reg_lsb = (uint16_t)((buffer[4 * i + 2] << 8) | buffer[4 * i + 3]);

        uint8_t exp = (uint8_t)((reg_msb & OPT4048_EXPONENT_CH_X_Mask) >> OPT4048_EXPONENT_CH_X_Pos);
        uint32_t msb_part = (uint32_t)((reg_msb & OPT4048_RESULT_MSB_CH_X_Mask) >> OPT4048_RESULT_MSB_CH_X_Pos);
        uint32_t lsb_part = (uint32_t)((reg_lsb & OPT4048_RESULT_LSB_CH_X_Mask) >> OPT4048_RESULT_LSB_CH_X_Pos);
        uint32_t mantissa = (msb_part << 8) | lsb_part;

        uint8_t counter = (uint8_t)((reg_lsb & OPT4048_COUNTER_CH_X_Mask) >> OPT4048_COUNTER_CH_X_Pos);
        uint8_t crc_rx  = (uint8_t)((reg_lsb & OPT4048_CRC_CH_X_Mask)     >> OPT4048_CRC_CH_X_Pos);

        /* Hardware data integrity verification */
        uint8_t crc_calc = OPT4048_CalculateCRC(exp, mantissa, counter);
        if (crc_rx != crc_calc)
        {
            return SENSOR_ERR_COMM; /* Data corrupted over I2C bus */
        }

        rawChannels->exponent[i] = exp;
        rawChannels->mantissa[i] = mantissa;
        rawChannels->counter[i]  = counter;
        rawChannels->crc[i]      = crc_rx;
        rawChannels->adc[i]      = (double)(((uint64_t)mantissa) << exp);
    }

    /* Verify channel synchronization across the burst frame */
    if ((rawChannels->counter[0] != rawChannels->counter[1]) ||
        (rawChannels->counter[0] != rawChannels->counter[2]) ||
        (rawChannels->counter[0] != rawChannels->counter[3]))
    {
        return SENSOR_ERR_BUSY; /* Channels acquired across different internal conversion frames */
    }

    opt4048->_lastCounter = rawChannels->counter[0];

    return SENSOR_OK;
}

/**
  * @brief  Read the sensor and calculate CIE 1931 XYZ, Chromaticity (x, y, z), Lux, CCT and sRGB.
  * @param  opt4048 Pointer to an OPT4048_HandleTypeDef structure.
  * @param  colorData Pointer to an OPT4048_ColorData_TypeDef structure to store results.
  * @retval Sensor status (Sensor_StatusTypeDef).
  */
Sensor_StatusTypeDef OPT4048_GetColorData(OPT4048_HandleTypeDef *opt4048, OPT4048_ColorData_TypeDef *colorData)
{
    if (opt4048 == NULL || colorData == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    OPT4048_RawChannels_TypeDef raw;
    Sensor_StatusTypeDef status = OPT4048_ReadRawChannels(opt4048, &raw);
    if (status != SENSOR_OK)
    {
        return status;
    }

    /* 1. Complete 4x4 matrix dot product (TI Datasheet Equation 8) */
    double X = 0.0, Y = 0.0, Z = 0.0, lux = 0.0;
    for (uint8_t i = 0; i < OPT4048_NUMBER_OF_CHANNELS; i++)
    {
        X   += raw.adc[i] * opt4048->_cieMatrix[i][0];
        Y   += raw.adc[i] * opt4048->_cieMatrix[i][1];
        Z   += raw.adc[i] * opt4048->_cieMatrix[i][2];
        lux += raw.adc[i] * opt4048->_cieMatrix[i][3];
    }

    if (lux < 0.0)
    {
        lux = 0.0;
    }

    colorData->X = X;
    colorData->Y = Y;
    colorData->Z = Z;
    colorData->lux = lux;

    /* 2. Calculate CIE 1931 chromaticity coordinates (x, y, z) */
    double sum = X + Y + Z;
    colorData->cieSum = sum;

    double x, y, z;
    if (sum > OPT4048_DARK_THRESHOLD_SUM && lux > OPT4048_DARK_THRESHOLD_LUX)
    {
        double invSum = 1.0 / sum;
        x = X * invSum;
        y = Y * invSum;
        z = Z * invSum;

        /* 3. Calculate Correlated Color Temperature (CCT in Kelvin) */
        colorData->cct = OPT4048_CalculateCCT(x, y);
    }
    else
    {
        /* In dark state / absence of light, position chromaticity at neutral D65 white point */
        x = OPT4048_D65_WHITE_POINT_X;
        y = OPT4048_D65_WHITE_POINT_Y;
        z = OPT4048_D65_WHITE_POINT_Z;

        /* Suppress CCT calculation in darkness */
        colorData->cct = 0.0;
    }

    colorData->x = x;
    colorData->y = y;
    colorData->z = z;

    /* 4. Convert XYZ to sRGB (D65 illuminant matrix) */
    float rLin, gLin, bLin;

    if (sum <= OPT4048_DARK_THRESHOLD_SUM || lux <= OPT4048_DARK_THRESHOLD_LUX)
    {
        /* In total darkness, force black sRGB output */
        rLin = 0.0f;
        gLin = 0.0f;
        bLin = 0.0f;
    }
    else if (opt4048->_srgbMode == OPT4048_SRGB_MODE_LUMINANCE && opt4048->_whiteRefY > 0.0)
    {
        /* Luminance-scaled absolute sRGB: preserve physical lightness/darkness relative to white reference */
        double yRel = lux / opt4048->_whiteRefY;
        if (yRel < 0.0) yRel = 0.0;
        if (yRel > 1.0) yRel = 1.0;

        double invY = (y > 0.0) ? (1.0 / y) : 0.0;
        double X_norm = x * invY * yRel;
        double Y_norm = yRel;
        double Z_norm = (1.0 - x - y) * invY * yRel;

        rLin =  3.2404542f * (float)X_norm - 1.5371385f * (float)Y_norm - 0.4985314f * (float)Z_norm;
        gLin = -0.9692660f * (float)X_norm + 1.8760108f * (float)Y_norm + 0.0415560f * (float)Z_norm;
        bLin =  0.0556434f * (float)X_norm - 0.2040259f * (float)Y_norm + 1.0572252f * (float)Z_norm;

        /* Lower and upper clamping for valid sRGB gamut */
        if (rLin < 0.0f) rLin = 0.0f;
        if (rLin > 1.0f) rLin = 1.0f;
        if (gLin < 0.0f) gLin = 0.0f;
        if (gLin > 1.0f) gLin = 1.0f;
        if (bLin < 0.0f) bLin = 0.0f;
        if (bLin > 1.0f) bLin = 1.0f;
    }
    else
    {
        /* Chromaticity mode: normalize relative to peak channel (hue visualizer) */
        rLin =  3.2404542f * (float)x - 1.5371385f * (float)y - 0.4985314f * (float)z;
        gLin = -0.9692660f * (float)x + 1.8760108f * (float)y + 0.0415560f * (float)z;
        bLin =  0.0556434f * (float)x - 0.2040259f * (float)y + 1.0572252f * (float)z;

        if (rLin < 0.0f) rLin = 0.0f;
        if (gLin < 0.0f) gLin = 0.0f;
        if (bLin < 0.0f) bLin = 0.0f;

        float maxLin = rLin;
        if (gLin > maxLin) maxLin = gLin;
        if (bLin > maxLin) maxLin = bLin;

        if (maxLin > 0.0f)
        {
            float invMax = 1.0f / maxLin;
            rLin *= invMax;
            gLin *= invMax;
            bLin *= invMax;
        }
    }

    /* Fast FPU gamma approximation using sqrtf */
    float rGamma = sqrtf(rLin);
    float gGamma = sqrtf(gLin);
    float bGamma = sqrtf(bLin);

    colorData->r_norm = rGamma;
    colorData->g_norm = gGamma;
    colorData->b_norm = bGamma;

    colorData->r = (uint8_t)(rGamma * 255.0f + 0.5f);
    colorData->g = (uint8_t)(gGamma * 255.0f + 0.5f);
    colorData->b = (uint8_t)(bGamma * 255.0f + 0.5f);

    /* Cache results in handle */
    opt4048->_lastData = *colorData;

    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetLux(OPT4048_HandleTypeDef *opt4048, double *lux)
{
    if (lux == NULL) return SENSOR_ERR_PARAM;
    OPT4048_ColorData_TypeDef data;
    Sensor_StatusTypeDef status = OPT4048_GetColorData(opt4048, &data);
    if (status != SENSOR_OK) return status;

    *lux = data.lux;
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetCIE(OPT4048_HandleTypeDef *opt4048, double *x, double *y, double *z)
{
    if (x == NULL || y == NULL || z == NULL) return SENSOR_ERR_PARAM;
    OPT4048_ColorData_TypeDef data;
    Sensor_StatusTypeDef status = OPT4048_GetColorData(opt4048, &data);
    if (status != SENSOR_OK) return status;

    *x = data.x;
    *y = data.y;
    *z = data.z;
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetCCT(OPT4048_HandleTypeDef *opt4048, double *cct)
{
    if (cct == NULL) return SENSOR_ERR_PARAM;
    OPT4048_ColorData_TypeDef data;
    Sensor_StatusTypeDef status = OPT4048_GetColorData(opt4048, &data);
    if (status != SENSOR_OK) return status;

    *cct = data.cct;
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetRGB(OPT4048_HandleTypeDef *opt4048, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (r == NULL || g == NULL || b == NULL) return SENSOR_ERR_PARAM;
    OPT4048_ColorData_TypeDef data;
    Sensor_StatusTypeDef status = OPT4048_GetColorData(opt4048, &data);
    if (status != SENSOR_OK) return status;

    *r = data.r;
    *g = data.g;
    *b = data.b;
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_SetCalibrationMatrix(OPT4048_HandleTypeDef *opt4048, const double matrix[4][4])
{
    if (opt4048 == NULL || matrix == NULL)
    {
        return SENSOR_ERR_PARAM;
    }
    memcpy(opt4048->_cieMatrix, matrix, sizeof(opt4048->_cieMatrix));
    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_ResetCalibrationMatrix(OPT4048_HandleTypeDef *opt4048)
{
    if (opt4048 == NULL)
    {
        return SENSOR_ERR_PARAM;
    }
    memcpy(opt4048->_cieMatrix, defaultCieMatrix, sizeof(opt4048->_cieMatrix));
    return SENSOR_OK;
}

/* =======================================================================================
   sRGB CALCULATION MODE & WHITE REFERENCE CALIBRATION
   ======================================================================================= */

Sensor_StatusTypeDef OPT4048_SetSRGBMode(OPT4048_HandleTypeDef *opt4048, OPT4048_SRGB_Mode_TypeDef mode, double whiteRefY)
{
    if (opt4048 == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    opt4048->_srgbMode = mode;
    if (whiteRefY > 0.0)
    {
        opt4048->_whiteRefY = whiteRefY;
    }

    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_GetSRGBMode(OPT4048_HandleTypeDef *opt4048, OPT4048_SRGB_Mode_TypeDef *mode, double *whiteRefY)
{
    if (opt4048 == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    if (mode != NULL)
    {
        *mode = opt4048->_srgbMode;
    }
    if (whiteRefY != NULL)
    {
        *whiteRefY = opt4048->_whiteRefY;
    }

    return SENSOR_OK;
}

Sensor_StatusTypeDef OPT4048_CalibrateWhiteReference(OPT4048_HandleTypeDef *opt4048)
{
    if (opt4048 == NULL)
    {
        return SENSOR_ERR_PARAM;
    }

    if (opt4048->_lastData.lux > 0.0)
    {
        opt4048->_whiteRefY = opt4048->_lastData.lux;
        opt4048->_srgbMode = OPT4048_SRGB_MODE_LUMINANCE;
        return SENSOR_OK;
    }

    return SENSOR_ERR_PARAM;
}
