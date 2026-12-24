#ifndef UI_MANAGER_H_
#define UI_MANAGER_H_

#include "main.h"
#include "color_monitor.h"
#include "HMI_Manager.h"
#include "lvgl_port.h"
#include "ui.h"
#include "sensor_status.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    const HMI_Manager_InitTypeDef   *pHmiConfig;
    uint32_t                         refreshPeriodMs;
    uint8_t                          defaultBrightness;
} UIManager_InitTypeDef;

typedef struct
{
    const UIManager_InitTypeDef     *pInit;
    ColorMonitor_HandleTypeDef      *hColor;
    HMI_Manager_HandleTypeDef        hHmi;
    enum ScreensEnum                 activeScreen;
    OPT4048_SRGB_Mode_TypeDef        emiSrgbMode;
    uint32_t                         lastRefreshTick;
    uint32_t                         lastSampleCount;
    uint32_t                         lastDiagTick;
    uint8_t                          currentBrightness;
    bool                             isReady;
    bool                             isHold;
    bool                             isEmiHold;
    bool                             isLedTestOn;
} UIManager_HandleTypeDef;

Sensor_StatusTypeDef UIManager_Init(UIManager_HandleTypeDef *hUi, const UIManager_InitTypeDef *pInit);
Sensor_StatusTypeDef UIManager_AttachSensor(UIManager_HandleTypeDef *hUi, ColorMonitor_HandleTypeDef *hColor);
void UIManager_Task(UIManager_HandleTypeDef *hUi);

#ifdef __cplusplus
}
#endif

#endif /* UI_MANAGER_H_ */
