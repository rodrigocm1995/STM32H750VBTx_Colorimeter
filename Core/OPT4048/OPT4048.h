/**
  *******************************************************************************************
  * @file           : OPT4048.h
  * @brief          : Header file for OPT4048 High-Speed High-Precision Tristimulus XYZ Color Sensor Driver
  *******************************************************************************************
  * @attention
  *
  * The OPT4048 is a single-chip high-resolution color and ambient light sensor capable of
  * measuring four optical channels simultaneously, each equipped with precision engineered
  * spectral interference filters:
  * - Channels 0, 1, 2: Closely match the CIE 1931 XYZ tristimulus spectral curves (X, Y, Z)
  *   with strong infrared (IR) rejection (> 99% typical, especially at 850 nm and 940 nm).
  * - Channel 3: Clear wide-bandwidth channel capturing the visible and near-IR spectrum.
  *
  * With measurements from these channels, the driver extracts:
  * (I)   Illuminance (lux) with photopic human-eye response.
  * (II)  CIE 1931 (x, y) and (u', v') chromaticity coordinates.
  * (III) Correlated Color Temperature (CCT in Kelvin) via the McCamy polynomial.
  * (IV)  sRGB color values (both 8-bit discrete [0-255] and normalized float [0.0-1.0]).
  *
  * @details
  * OPT4048 Key Features:
  * - High precision, high-speed color light-to-digital conversion over I2C/SMBus interface.
  * - Four-channel sensing with precision optical filters and deep IR rejection.
  * - Semi-logarithmic measurement architecture with 7 binary logarithmic full-scale ranges.
  * - Built-in automatic full-scale light range selection logic (independent per channel).
  * - 26 bits of effective dynamic range from 2.15 mlux to 144 klux.
  * - 12 configurable integration times from 600 µs to 800 ms per channel.
  * - Internal 4-bit sample counter and hardware CRC for robust communication verification.
  * - Flexible interrupt system with programmable high/low thresholds and channel selector.
  * - Low operating current: 24 µA (typ) with ultra-low power standby: 2 µA (typ).
  * - Operating temperature range: -40 °C to +85 °C.
  * - Wide power-supply range: 1.6 V to 3.6 V (5.5 V tolerant I/Os).
  *
  * @note
  * Formula to translate result registers into physical linear ADC codes:
  * \f$ \text{Mantissa} = (\text{RESULT\_MSB}[11:0] \ll 8) \mid \text{RESULT\_LSB}[7:0] \f$
  * \f$ \text{ADC\_Code} = \text{Mantissa} \times 2^{\text{EXPONENT}[3:0]} \f$
  *
  * Tristimulus and Lux transformation (Datasheet Section 9.2.4, Equation 8):
  * \f$ \begin{bmatrix} X & Y & Z & \text{Lux} \end{bmatrix} = \begin{bmatrix} \text{ADC}_0 & \text{ADC}_1 & \text{ADC}_2 & \text{ADC}_3 \end{bmatrix} \times [M_{4\times 4}] \f$
  *
  *******************************************************************************************
  */

#ifndef INC_OPT4048_H_
#define INC_OPT4048_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "main.h"
#include "sensor_status.h"

/* =======================================================================================
   DEVICE ADDRESS & TRIAL DEFINITIONS
   ======================================================================================= */
#define OPT4048_ADDRESS_GND                       (0x44U) /* ADDR pin tied to GND (default) */
#define OPT4048_ADDRESS_VDD                       (0x45U) /* ADDR pin tied to VDD */
#define OPT4048_ADDRESS_SDA                       (0x46U) /* ADDR pin tied to SDA */
#define OPT4048_ADDRESS_SCL                       (0x47U) /* ADDR pin tied to SCL */
#define OPT4048_ADDRESS                           OPT4048_ADDRESS_GND
#define OPT4048_TRIALS                            (5U)
#define OPT4048_NUMBER_OF_CHANNELS                (4U)

/* =======================================================================================
   DEVICE IDENTIFICATION CONSTANTS
   ======================================================================================= */
#define OPT4048_DEVICE_ID_VALUE                   (0x0821U) /* Expected OPT4048 Device ID (Reg 0x11) */

/* =======================================================================================
   OPTICAL & COLORIMETRIC REFERENCE CONSTANTS
   ======================================================================================= */
#define OPT4048_D65_WHITE_POINT_X                 (0.31271) /* Standard CIE 1931 D65 reference white x */
#define OPT4048_D65_WHITE_POINT_Y                 (0.32902) /* Standard CIE 1931 D65 reference white y */
#define OPT4048_D65_WHITE_POINT_Z                 (0.35827) /* Standard CIE 1931 D65 reference white z (1 - x - y) */
#define OPT4048_DARK_THRESHOLD_SUM                (0.05)    /* Minimum tristimulus sum (X+Y+Z) required for chromaticity */
#define OPT4048_DARK_THRESHOLD_LUX                (0.01)    /* Minimum illuminance threshold in Lux */

/* =======================================================================================
   REGISTER MAP
   ======================================================================================= */
#define OPT4048_REG_CH0_0                         (0x00U) /* Channel 0 Result MSB (R) */
#define OPT4048_REG_CH0_1                         (0x01U) /* Channel 0 Result LSB, Counter, CRC (R) */
#define OPT4048_REG_CH1_0                         (0x02U) /* Channel 1 Result MSB (R) */
#define OPT4048_REG_CH1_1                         (0x03U) /* Channel 1 Result LSB, Counter, CRC (R) */
#define OPT4048_REG_CH2_0                         (0x04U) /* Channel 2 Result MSB (R) */
#define OPT4048_REG_CH2_1                         (0x05U) /* Channel 2 Result LSB, Counter, CRC (R) */
#define OPT4048_REG_CH3_0                         (0x06U) /* Channel 3 Result MSB (R) */
#define OPT4048_REG_CH3_1                         (0x07U) /* Channel 3 Result LSB, Counter, CRC (R) */
#define OPT4048_REG_THRESHOLD_LOW                 (0x08U) /* Low Limit Threshold (R/W) */
#define OPT4048_REG_THRESHOLD_HIGH                (0x09U) /* High Limit Threshold (R/W) */
#define OPT4048_REG_CONFIGURATION                 (0x0AU) /* Configuration Register (R/W) */
#define OPT4048_REG_CONFIGURATION_1               (0x0BU) /* Configuration 1 Register (R/W) */
#define OPT4048_REG_MASK_ENABLE                   (0x0CU) /* Mask and Flag Status Register (R/W) */
#define OPT4048_REG_DEVICE_ID                     (0x11U) /* Device ID Register (R) */

/* =======================================================================================
   BITFIELD DEFINITIONS FOR CONFIGURATION REGISTER (0x0A)
   ======================================================================================= */

/* FAULT_COUNT[1:0]: Number of consecutive fault cycles (Bits 1:0) */
#define OPT4048_FAULT_COUNT_Pos                   (0U)
#define OPT4048_FAULT_COUNT_Mask                  (0x3U << OPT4048_FAULT_COUNT_Pos)
#define OPT4048_FAULT_COUNT                       OPT4048_FAULT_COUNT_Mask

/* INT_POL: Alert pin electrical polarity (Bit 2) */
#define OPT4048_INT_POL_Pos                       (2U)
#define OPT4048_INT_POL_Mask                      (0x1U << OPT4048_INT_POL_Pos)
#define OPT4048_INT_POL                           OPT4048_INT_POL_Mask

/* LATCH: Latched window / Hysteresis interrupt style (Bit 3) */
#define OPT4048_LATCH_Pos                         (3U)
#define OPT4048_LATCH_Mask                        (0x1U << OPT4048_LATCH_Pos)
#define OPT4048_LATCH                             OPT4048_LATCH_Mask

/* OPERATING_MODE[1:0]: Sensor operating mode (Bits 5:4) */
#define OPT4048_OPERATING_MODE_Pos                (4U)
#define OPT4048_OPERATING_MODE_Mask               (0x3U << OPT4048_OPERATING_MODE_Pos)
#define OPT4048_OPERATING_MODE                    OPT4048_OPERATING_MODE_Mask

/* CONVERSION_TIME[3:0]: Single-channel conversion integration time (Bits 9:6) */
#define OPT4048_CONVERSION_TIME_Pos               (6U)
#define OPT4048_CONVERSION_TIME_Mask              (0xFU << OPT4048_CONVERSION_TIME_Pos)
#define OPT4048_CONVERSION_TIME                   OPT4048_CONVERSION_TIME_Mask

/* RANGE[3:0]: Measurement full-scale range (Bits 13:10) */
#define OPT4048_RANGE_Pos                         (10U)
#define OPT4048_RANGE_Mask                        (0xFU << OPT4048_RANGE_Pos)
#define OPT4048_RANGE                             OPT4048_RANGE_Mask

/* QWAKE: Quick Wake mode enable (Bit 15) */
#define OPT4048_QWAKE_Pos                         (15U)
#define OPT4048_QWAKE_Mask                        (0x1U << OPT4048_QWAKE_Pos)
#define OPT4048_QWAKE                             OPT4048_QWAKE_Mask

/* =======================================================================================
   BITFIELD DEFINITIONS FOR CONFIGURATION_1 REGISTER (0x0B)
   ======================================================================================= */

/* I2C_BURST: Sequential read auto-increment enable (Bit 0) */
#define OPT4048_I2C_BURST_Pos                     (0U)
#define OPT4048_I2C_BURST_Mask                    (0x1U << OPT4048_I2C_BURST_Pos)
#define OPT4048_I2C_BURST                         OPT4048_I2C_BURST_Mask

/* INT_CFG[1:0]: Interrupt output trigger configuration (Bits 3:2) */
#define OPT4048_INT_CFG_Pos                       (2U)
#define OPT4048_INT_CFG_Mask                      (0x3U << OPT4048_INT_CFG_Pos)
#define OPT4048_INT_CFG                           OPT4048_INT_CFG_Mask

/* INT_DIR: INT pin direction input/output (Bit 4) */
#define OPT4048_INT_DIR_Pos                       (4U)
#define OPT4048_INT_DIR_Mask                      (0x1U << OPT4048_INT_DIR_Pos)
#define OPT4048_INT_DIR                           OPT4048_INT_DIR_Mask

/* THRESHOLD_CH_SEL[1:0]: Channel mapped to interrupt comparison (Bits 6:5) */
#define OPT4048_THRESHOLD_CH_SEL_Pos              (5U)
#define OPT4048_THRESHOLD_CH_SEL_Mask             (0x3U << OPT4048_THRESHOLD_CH_SEL_Pos)
#define OPT4048_THRESHOLD_CH_SEL                  OPT4048_THRESHOLD_CH_SEL_Mask

/* RESERVED_128: Factory fixed bits 15:7 (Default value = 128 = 0x80) */
#define OPT4048_RESERVED_128_Pos                  (7U)
#define OPT4048_RESERVED_128_Mask                 (0x1FFU << OPT4048_RESERVED_128_Pos)
#define OPT4048_RESERVED_128                      OPT4048_RESERVED_128_Mask

/* =======================================================================================
   BITFIELD DEFINITIONS FOR MASK_ENABLE REGISTER (0x0C)
   ======================================================================================= */

/* FLAG_L: Low limit threshold comparison flag (Bit 0) */
#define OPT4048_FLAG_L_Pos                        (0U)
#define OPT4048_FLAG_L_Mask                       (0x1U << OPT4048_FLAG_L_Pos)
#define OPT4048_FLAG_L                            OPT4048_FLAG_L_Mask

/* FLAG_H: High limit threshold comparison flag (Bit 1) */
#define OPT4048_FLAG_H_Pos                        (1U)
#define OPT4048_FLAG_H_Mask                       (0x1U << OPT4048_FLAG_H_Pos)
#define OPT4048_FLAG_H                            OPT4048_FLAG_H_Mask

/* CONVERSION_READY_FLAG: Data ready flag (Bit 2) */
#define OPT4048_CONVERSION_READY_FLAG_Pos         (2U)
#define OPT4048_CONVERSION_READY_FLAG_Mask        (0x1U << OPT4048_CONVERSION_READY_FLAG_Pos)
#define OPT4048_CONVERSION_READY_FLAG             OPT4048_CONVERSION_READY_FLAG_Mask

/* OVERLOAD_FLAG: ADC saturation / overflow flag (Bit 3) */
#define OPT4048_OVERLOAD_FLAG_Pos                 (3U)
#define OPT4048_OVERLOAD_FLAG_Mask                (0x1U << OPT4048_OVERLOAD_FLAG_Pos)
#define OPT4048_OVERLOAD_FLAG                     OPT4048_OVERLOAD_FLAG_Mask

/* =======================================================================================
   BITFIELD DEFINITIONS FOR RESULT REGISTERS (CHx_0 and CHx_1)
   ======================================================================================= */

/* In Register CHx_0 (16-bit): */
#define OPT4048_EXPONENT_CH_X_Pos                 (12U)
#define OPT4048_EXPONENT_CH_X_Mask                (0xFU << OPT4048_EXPONENT_CH_X_Pos)
#define OPT4048_EXPONENT_CH_X                     OPT4048_EXPONENT_CH_X_Mask

#define OPT4048_RESULT_MSB_CH_X_Pos               (0U)
#define OPT4048_RESULT_MSB_CH_X_Mask              (0xFFFU << OPT4048_RESULT_MSB_CH_X_Pos)
#define OPT4048_RESULT_MSB_CH_X                   OPT4048_RESULT_MSB_CH_X_Mask

/* In Register CHx_1 (16-bit): */
#define OPT4048_RESULT_LSB_CH_X_Pos               (8U)
#define OPT4048_RESULT_LSB_CH_X_Mask              (0xFFU << OPT4048_RESULT_LSB_CH_X_Pos)
#define OPT4048_RESULT_LSB_CH_X                   OPT4048_RESULT_LSB_CH_X_Mask

#define OPT4048_COUNTER_CH_X_Pos                  (4U)
#define OPT4048_COUNTER_CH_X_Mask                 (0xFU << OPT4048_COUNTER_CH_X_Pos)
#define OPT4048_COUNTER_CH_X                      OPT4048_COUNTER_CH_X_Mask

#define OPT4048_CRC_CH_X_Pos                      (0U)
#define OPT4048_CRC_CH_X_Mask                     (0xFU << OPT4048_CRC_CH_X_Pos)
#define OPT4048_CRC_CH_X                          OPT4048_CRC_CH_X_Mask

/* =======================================================================================
   ENUMERATIONS
   ======================================================================================= */

/**
  * @brief OPT4048 Fault Count Selection (FAULT_COUNT[1:0]).
  */
typedef enum
{
    OPT4048_FAULT_COUNT_1                         = 0x0U, /* Trigger alert on 1 fault cycle (00b) */
    OPT4048_FAULT_COUNT_2                         = 0x1U, /* Trigger alert on 2 consecutive faults (01b) */
    OPT4048_FAULT_COUNT_4                         = 0x2U, /* Trigger alert on 4 consecutive faults (10b) */
    OPT4048_FAULT_COUNT_8                         = 0x3U  /* Trigger alert on 8 consecutive faults (11b) */
} OPT4048_FaultCount_TypeDef;

/**
  * @brief OPT4048 Alert/INT Pin Electrical Polarity Selection (INT_POL).
  */
typedef enum
{
    OPT4048_ALERT_POL_ACTIVE_LOW                  = 0x0U, /* Alert pin is active low open-drain/push-pull (default, 0b) */
    OPT4048_ALERT_POL_ACTIVE_HIGH                 = 0x1U  /* Alert pin is active high (1b) */
} OPT4048_AlertPinPol_TypeDef;

/**
  * @brief OPT4048 Latch Mode Selection (LATCH).
  */
typedef enum
{
    OPT4048_LATCH_HYSTERESIS                      = 0x0U, /* Hysteresis style: clears when returning to normal limits (0b) */
    OPT4048_LATCH_WINDOW                          = 0x1U  /* Latched window style: pin and flags remain latched until read (1b) */
} OPT4048_Latch_TypeDef;

/**
  * @brief OPT4048 Operating Mode Selection (OPERATING_MODE[1:0]).
  */
typedef enum
{
    OPT4048_MODE_SHUTDOWN                         = 0x0U, /* Ultra-low power standby/shutdown mode (00b) */
    OPT4048_MODE_FORCED_AUTORANGE_ONE_SHOT        = 0x1U, /* Single-shot measurement with forced automatic range (01b) */
    OPT4048_MODE_ONE_SHOT                         = 0x2U, /* Single-shot measurement with manual range (10b) */
    OPT4048_MODE_CONTINUOUS                       = 0x3U  /* Continuous measurement conversions (11b) */
} OPT4048_Mode_TypeDef;

/**
  * @brief OPT4048 Single-Channel Conversion (Integration) Time Selection (CONVERSION_TIME[3:0]).
  * @note Total 4-channel measurement cycle time is 4 times the selected value.
  */
typedef enum
{
    OPT4048_CONV_TIME_600_US                      = 0x0U, /* 600 µs (Total 4-channel cycle: 2.4 ms) */
    OPT4048_CONV_TIME_1_MS                        = 0x1U, /* 1.0 ms (Total 4-channel cycle: 4.0 ms) */
    OPT4048_CONV_TIME_1_8_MS                      = 0x2U, /* 1.8 ms (Total 4-channel cycle: 7.2 ms) */
    OPT4048_CONV_TIME_3_4_MS                      = 0x3U, /* 3.4 ms (Total 4-channel cycle: 13.6 ms) */
    OPT4048_CONV_TIME_6_5_MS                      = 0x4U, /* 6.5 ms (Total 4-channel cycle: 26.0 ms) */
    OPT4048_CONV_TIME_12_7_MS                     = 0x5U, /* 12.7 ms (Total 4-channel cycle: 50.8 ms) */
    OPT4048_CONV_TIME_25_MS                       = 0x6U, /* 25.0 ms (Total 4-channel cycle: 100.0 ms) */
    OPT4048_CONV_TIME_50_MS                       = 0x7U, /* 50.0 ms (Total 4-channel cycle: 200.0 ms) */
    OPT4048_CONV_TIME_100_MS                      = 0x8U, /* 100.0 ms (Total 4-channel cycle: 400.0 ms) */
    OPT4048_CONV_TIME_200_MS                      = 0x9U, /* 200.0 ms (Total 4-channel cycle: 800.0 ms) */
    OPT4048_CONV_TIME_400_MS                      = 0xAU, /* 400.0 ms (Total 4-channel cycle: 1.6 s) */
    OPT4048_CONV_TIME_800_MS                      = 0xBU  /* 800.0 ms (Total 4-channel cycle: 3.2 s) */
} OPT4048_ConvTime_TypeDef;

/**
  * @brief OPT4048 Full-Scale Measurement Range Selection (RANGE[3:0]).
  * @note Automatic range mode dynamically optimizes range independently for each channel.
  */
typedef enum
{
    OPT4048_RANGE_2254_LUX                        = 0x0U, /* Manual range up to 2.25 klux (0000b) */
    OPT4048_RANGE_4509_LUX                        = 0x1U, /* Manual range up to 4.5 klux (0001b) */
    OPT4048_RANGE_9018_LUX                        = 0x2U, /* Manual range up to 9.0 klux (0010b) */
    OPT4048_RANGE_18036_LUX                       = 0x3U, /* Manual range up to 18.0 klux (0011b) */
    OPT4048_RANGE_36071_LUX                       = 0x4U, /* Manual range up to 36.0 klux (0100b) */
    OPT4048_RANGE_72142_LUX                       = 0x5U, /* Manual range up to 72.0 klux (0101b) */
    OPT4048_RANGE_144284_LUX                      = 0x6U, /* Manual range up to 144.0 klux (0110b) */
    OPT4048_RANGE_AUTO                            = 0xCU  /* Automatic dynamic range selection (default, 1100b) */
} OPT4048_Range_TypeDef;

/**
  * @brief OPT4048 Quick Wake Mode Selection (QWAKE).
  */
typedef enum
{
    OPT4048_QUICK_WAKE_DISABLED                   = 0x0U, /* Quick Wake disabled (default, 0b) */
    OPT4048_QUICK_WAKE_ENABLED                    = 0x1U  /* Quick Wake enabled (1b) */
} OPT4048_QuickWake_TypeDef;

/**
  * @brief OPT4048 I2C Sequential Readout Mode (I2C_BURST).
  */
typedef enum
{
    OPT4048_I2C_BURST_DISABLED                    = 0x0U, /* Standard single register read (0b) */
    OPT4048_I2C_BURST_ENABLED                     = 0x1U  /* Sequential auto-increment read enabled (default, 1b) */
} OPT4048_I2CBurst_TypeDef;

/**
  * @brief OPT4048 Interrupt Pin Trigger Behavior Configuration (INT_CFG[1:0]).
  */
typedef enum
{
    OPT4048_INT_CFG_SMBUS_ALERT                   = 0x0U, /* SMBus Alert response protocol (00b) */
    OPT4048_INT_CFG_DATA_READY_PER_CHANNEL        = 0x1U, /* Interrupt pulse after each channel conversion (01b) */
    OPT4048_INT_CFG_DATA_READY_ALL_CHANNELS       = 0x2U  /* Interrupt pulse after all 4 channels complete (10b) */
} OPT4048_IntCfg_TypeDef;

/**
  * @brief OPT4048 INT Pin Electrical Direction Selection (INT_DIR).
  */
typedef enum
{
    OPT4048_INT_DIR_INPUT                         = 0x0U, /* INT pin acts as hardware synchronized trigger input (0b) */
    OPT4048_INT_DIR_OUTPUT                        = 0x1U  /* INT pin acts as interrupt output (default, 1b) */
} OPT4048_IntDir_TypeDef;

/**
  * @brief OPT4048 Threshold Comparison Channel Selection (THRESHOLD_CH_SEL[1:0]).
  */
typedef enum
{
    OPT4048_THRESHOLD_CH_0                        = 0x0U, /* Channel 0 (X tristimulus / Red-dominant) (00b) */
    OPT4048_THRESHOLD_CH_1                        = 0x1U, /* Channel 1 (Y tristimulus / Green photopic) (01b) */
    OPT4048_THRESHOLD_CH_2                        = 0x2U, /* Channel 2 (Z tristimulus / Blue) (10b) */
    OPT4048_THRESHOLD_CH_3                        = 0x3U  /* Channel 3 (Clear / Wide-bandwidth) (11b) */
} OPT4048_ChThreshold_TypeDef;

/**
  * @brief Conversion Ready Flag State (CRF).
  */
typedef enum
{
    OPT4048_CONV_NOT_READY                        = 0x0U, /* Conversion currently in progress (0b) */
    OPT4048_CONV_READY                            = 0x1U  /* New conversion data ready in registers (1b) */
} OPT4048_ConvReady_TypeDef;

/**
  * @brief Measurement Overload/Saturation Flag State.
  */
typedef enum
{
    OPT4048_OVERLOAD_NORMAL                       = 0x0U, /* No measurement overload detected (0b) */
    OPT4048_OVERLOAD_DETECTED                     = 0x1U  /* Measurement range saturated/overflowed (1b) */
} OPT4048_Overload_TypeDef;

/**
  * @brief OPT4048 sRGB Calculation Mode Selection.
  */
typedef enum
{
    OPT4048_SRGB_MODE_CHROMATICITY                = 0x0U, /* Normalized to peak channel (hue visualizer, default) */
    OPT4048_SRGB_MODE_LUMINANCE                   = 0x1U  /* Scaled by luminance relative to calibrated white reference */
} OPT4048_SRGB_Mode_TypeDef;

/* =======================================================================================
   MEASUREMENT & OUTPUT DATA STRUCTURES
   ======================================================================================= */

/**
  * @brief OPT4048 Calculated Colorimetry & Photometry Output Structure.
  */
typedef struct
{
    double                  X;          /* CIE 1931 X tristimulus value */
    double                  Y;          /* CIE 1931 Y tristimulus value (luminance) */
    double                  Z;          /* CIE 1931 Z tristimulus value */
    double                  x;          /* CIE 1931 x chromaticity coordinate (X / sum) */
    double                  y;          /* CIE 1931 y chromaticity coordinate (Y / sum) */
    double                  z;          /* CIE 1931 z chromaticity coordinate (Z / sum) */
    double                  cieSum;     /* Tristimulus sum (X + Y + Z) */
    double                  lux;        /* Ambient light intensity in Lux */
    double                  cct;        /* Correlated Color Temperature in Kelvin (McCamy) */
    uint8_t                 r;          /* sRGB Red component (0 - 255) */
    uint8_t                 g;          /* sRGB Green component (0 - 255) */
    uint8_t                 b;          /* sRGB Blue component (0 - 255) */
    float                   r_norm;     /* Normalized sRGB Red component (0.0f - 1.0f) */
    float                   g_norm;     /* Normalized sRGB Green component (0.0f - 1.0f) */
    float                   b_norm;     /* Normalized sRGB Blue component (0.0f - 1.0f) */
} OPT4048_ColorData_TypeDef;

/**
  * @brief OPT4048 Raw 4-Channel Measurement Structure.
  */
typedef struct
{
    uint32_t                mantissa[OPT4048_NUMBER_OF_CHANNELS]; /* 20-bit decoded mantissa per channel */
    uint8_t                 exponent[OPT4048_NUMBER_OF_CHANNELS]; /* 4-bit exponent per channel */
    uint8_t                 counter[OPT4048_NUMBER_OF_CHANNELS];  /* 4-bit sample counter per channel */
    uint8_t                 crc[OPT4048_NUMBER_OF_CHANNELS];      /* 4-bit hardware CRC per channel */
    double                  adc[OPT4048_NUMBER_OF_CHANNELS];      /* Linearized ADC codes: mantissa * 2^exponent */
} OPT4048_RawChannels_TypeDef;

/* =======================================================================================
   HANDLE STRUCTURE
   ======================================================================================= */

/**
  * @brief OPT4048 Sensor Handle Structure.
  */
typedef struct
{
    I2C_HandleTypeDef       *hi2c;           /* Pointer to HAL I2C handle */
    uint8_t                 _devAddress;     /* 7-bit physical I2C address */
    OPT4048_Range_TypeDef   _range;          /* Configured measurement range */
    OPT4048_ConvTime_TypeDef _convTime;      /* Configured conversion integration time */
    OPT4048_Mode_TypeDef    _mode;           /* Active operating mode */
    OPT4048_SRGB_Mode_TypeDef _srgbMode;     /* Active sRGB calculation mode */
    double                  _whiteRefY;      /* Calibrated white reference luminance (in Lux) */
    double                  _cieMatrix[4][4];/* Active 4x4 CIE XYZ & Lux transformation matrix */
    OPT4048_ColorData_TypeDef _lastData;     /* Cached last calculated measurement data */
    uint8_t                 _lastCounter;    /* Last verified sample counter */
} OPT4048_HandleTypeDef;

/* =======================================================================================
   PUBLIC FUNCTION PROTOTYPES
   ======================================================================================= */

/* --- Initialization & Device Control --- */
Sensor_StatusTypeDef OPT4048_Init(OPT4048_HandleTypeDef *opt4048, I2C_HandleTypeDef *i2c, uint8_t devAddress);
Sensor_StatusTypeDef OPT4048_ResetDevice(OPT4048_HandleTypeDef *opt4048);

/* --- Register Access Functions --- */
Sensor_StatusTypeDef OPT4048_GetDeviceID(OPT4048_HandleTypeDef *opt4048, uint16_t *value);
Sensor_StatusTypeDef OPT4048_GetConfigurationReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value);
Sensor_StatusTypeDef OPT4048_SetConfigurationReg(OPT4048_HandleTypeDef *opt4048, uint16_t value);
Sensor_StatusTypeDef OPT4048_GetConfiguration1Reg(OPT4048_HandleTypeDef *opt4048, uint16_t *value);
Sensor_StatusTypeDef OPT4048_SetConfiguration1Reg(OPT4048_HandleTypeDef *opt4048, uint16_t value);
Sensor_StatusTypeDef OPT4048_GetMaskEnableReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value);
Sensor_StatusTypeDef OPT4048_SetMaskEnableReg(OPT4048_HandleTypeDef *opt4048, uint16_t value);
Sensor_StatusTypeDef OPT4048_GetLowLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value);
Sensor_StatusTypeDef OPT4048_SetLowLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t value);
Sensor_StatusTypeDef OPT4048_GetHighLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t *value);
Sensor_StatusTypeDef OPT4048_SetHighLimitReg(OPT4048_HandleTypeDef *opt4048, uint16_t value);

/* --- Configuration Setters --- */
Sensor_StatusTypeDef OPT4048_SetFaultCount(OPT4048_HandleTypeDef *opt4048, OPT4048_FaultCount_TypeDef faultCount);
Sensor_StatusTypeDef OPT4048_SetAlertPinPolarity(OPT4048_HandleTypeDef *opt4048, OPT4048_AlertPinPol_TypeDef polarity);
Sensor_StatusTypeDef OPT4048_SetLatchMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Latch_TypeDef latchMode);
Sensor_StatusTypeDef OPT4048_SetMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Mode_TypeDef mode);
Sensor_StatusTypeDef OPT4048_SetConvTime(OPT4048_HandleTypeDef *opt4048, OPT4048_ConvTime_TypeDef convTime);
Sensor_StatusTypeDef OPT4048_SetRange(OPT4048_HandleTypeDef *opt4048, OPT4048_Range_TypeDef range);
Sensor_StatusTypeDef OPT4048_SetQuickWake(OPT4048_HandleTypeDef *opt4048, OPT4048_QuickWake_TypeDef quickWake);
Sensor_StatusTypeDef OPT4048_SetI2CBurst(OPT4048_HandleTypeDef *opt4048, OPT4048_I2CBurst_TypeDef burstMode);
Sensor_StatusTypeDef OPT4048_SetIntConfig(OPT4048_HandleTypeDef *opt4048, OPT4048_IntCfg_TypeDef intCfg);
Sensor_StatusTypeDef OPT4048_SetIntDirection(OPT4048_HandleTypeDef *opt4048, OPT4048_IntDir_TypeDef intDir);
Sensor_StatusTypeDef OPT4048_SetThresholdChannel(OPT4048_HandleTypeDef *opt4048, OPT4048_ChThreshold_TypeDef chSelect);

/* --- Configuration Getters --- */
Sensor_StatusTypeDef OPT4048_GetFaultCount(OPT4048_HandleTypeDef *opt4048, OPT4048_FaultCount_TypeDef *faultCount);
Sensor_StatusTypeDef OPT4048_GetAlertPinPolarity(OPT4048_HandleTypeDef *opt4048, OPT4048_AlertPinPol_TypeDef *polarity);
Sensor_StatusTypeDef OPT4048_GetLatchMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Latch_TypeDef *latchMode);
Sensor_StatusTypeDef OPT4048_GetMode(OPT4048_HandleTypeDef *opt4048, OPT4048_Mode_TypeDef *mode);
Sensor_StatusTypeDef OPT4048_GetConvTime(OPT4048_HandleTypeDef *opt4048, OPT4048_ConvTime_TypeDef *convTime);
Sensor_StatusTypeDef OPT4048_GetRange(OPT4048_HandleTypeDef *opt4048, OPT4048_Range_TypeDef *range);
Sensor_StatusTypeDef OPT4048_GetQuickWake(OPT4048_HandleTypeDef *opt4048, OPT4048_QuickWake_TypeDef *quickWake);
Sensor_StatusTypeDef OPT4048_GetI2CBurst(OPT4048_HandleTypeDef *opt4048, OPT4048_I2CBurst_TypeDef *burstMode);
Sensor_StatusTypeDef OPT4048_GetIntConfig(OPT4048_HandleTypeDef *opt4048, OPT4048_IntCfg_TypeDef *intCfg);
Sensor_StatusTypeDef OPT4048_GetIntDirection(OPT4048_HandleTypeDef *opt4048, OPT4048_IntDir_TypeDef *intDir);
Sensor_StatusTypeDef OPT4048_GetThresholdChannel(OPT4048_HandleTypeDef *opt4048, OPT4048_ChThreshold_TypeDef *chSelect);

/* --- Flag & Status Checks --- */
bool OPT4048_IsConversionReady(OPT4048_HandleTypeDef *opt4048);
bool OPT4048_IsOverloadFlagSet(OPT4048_HandleTypeDef *opt4048);
bool OPT4048_IsHighLimitFlagSet(OPT4048_HandleTypeDef *opt4048);
bool OPT4048_IsLowLimitFlagSet(OPT4048_HandleTypeDef *opt4048);

/* --- Measurement & Calibration Functions --- */
Sensor_StatusTypeDef OPT4048_ReadRawChannels(OPT4048_HandleTypeDef *opt4048, OPT4048_RawChannels_TypeDef *rawChannels);
Sensor_StatusTypeDef OPT4048_GetColorData(OPT4048_HandleTypeDef *opt4048, OPT4048_ColorData_TypeDef *colorData);
Sensor_StatusTypeDef OPT4048_GetLux(OPT4048_HandleTypeDef *opt4048, double *lux);
Sensor_StatusTypeDef OPT4048_GetCIE(OPT4048_HandleTypeDef *opt4048, double *x, double *y, double *z);
Sensor_StatusTypeDef OPT4048_GetCCT(OPT4048_HandleTypeDef *opt4048, double *cct);
Sensor_StatusTypeDef OPT4048_GetRGB(OPT4048_HandleTypeDef *opt4048, uint8_t *r, uint8_t *g, uint8_t *b);
Sensor_StatusTypeDef OPT4048_SetCalibrationMatrix(OPT4048_HandleTypeDef *opt4048, const double matrix[4][4]);
Sensor_StatusTypeDef OPT4048_ResetCalibrationMatrix(OPT4048_HandleTypeDef *opt4048);

/* --- sRGB Scaling & White Reference Calibration --- */
Sensor_StatusTypeDef OPT4048_SetSRGBMode(OPT4048_HandleTypeDef *opt4048, OPT4048_SRGB_Mode_TypeDef mode, double whiteRefY);
Sensor_StatusTypeDef OPT4048_GetSRGBMode(OPT4048_HandleTypeDef *opt4048, OPT4048_SRGB_Mode_TypeDef *mode, double *whiteRefY);
Sensor_StatusTypeDef OPT4048_CalibrateWhiteReference(OPT4048_HandleTypeDef *opt4048);

#ifdef __cplusplus
}
#endif

#endif /* INC_OPT4048_H_ */
