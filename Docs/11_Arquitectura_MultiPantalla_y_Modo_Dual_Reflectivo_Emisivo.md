# 11. Arquitectura Multi-Pantalla y Modo Dual (Reflectivo + Emisivo)

Este documento describe la unificación de la interfaz gráfica multi-pantalla en **EEZ Studio + LVGL v9.5.0** y la arquitectura de firmware en **modo dual** que permite conmutar en caliente entre el **Modo Reflectivo** (superficies físicas con LEDs y catálogo Pantone) y el **Modo Emisivo** (fuentes de luz, luxómetro Min/Max y temperatura de color CCT) sobre el `STM32H750VBT6` ejecutando en XIP desde la Flash QSPI `W25Q64JV`.

---

## 1. Mapa de Pantallas y Navegación

El proyecto unificado ([OPT4048_GUI.eez-project](../EEZ_Design/OPT4048_GUI/OPT4048_GUI.eez-project)) define las pantallas registradas en el enumerado `enum ScreensEnum` de [screens.h](../Core/UI/screens.h):

| ID (`ScreensEnum`) | Nombre en EEZ Studio | Rol funcional | Estado de implementación |
| :---: | :--- | :--- | :---: |
| `1` | `home_screen` | Pantalla de bienvenida (*COLOR LAB*): selección de modo Reflectivo, Emisivo y acceso a Ajustes | Activa (arranque) |
| `2` | `reflective_screen` | Colorímetro reflectivo: swatch Medido vs. Match, 3,656 Pantone + ΔE, `CIE L*a*b*`, diagrama `CIE 1931` (`Y%`), `Calib W/K` y `LIVE/HOLD` | Activa |
| `3` | `emissive_screen` | Luxómetro / colorímetro emisivo: swatch + sRGB (`LUM`/`CHR`), Iluminancia (`Actual/Min/Max`), barra CCT Mired (`2000–25000 K`), diagrama `CIE 1931` (`x, y, z`), `CAL. WHITE` y `LIVE/PAUSE` | Activa |
| `4` | `settings_screen` | Brillo PWM (`TIM3_CH4`), 12 tiempos de integración `OPT4048` (`600 us..800 ms`), toggle `CCM 3×3`, reset `W/K`, diagnóstico de hardware en vivo (`1 Hz`) y `Test LEDs 519A` | Activa |

### Flujo de navegación y transiciones direccionales (`320 ms`)

En lugar de depender de `loadScreen()` en `ui.c` (que EEZ Studio sobrescribe con `FADE_IN` en cada Build), `UIManager` implementa `UI_LoadScreenAnim()` sobre `lv_screen_load_anim()` con animaciones direccionales adaptadas al refresco `SPI1 @ 25 MHz` (~99 ms/frame):

```mermaid
flowchart LR
    HOME["home_screen (ID 1)\nCOLOR LAB"]
    REF["reflective_screen (ID 2)\nModo Reflectivo"]
    EMI["emissive_screen (ID 3)\nModo Emisivo"]
    SET["settings_screen (ID 4)\nAjustes y Diagnóstico"]

    HOME -->|"btn_go_to_reflective_screen\nMOVE_LEFT (320 ms)"| REF
    REF -->|"btn_go_to_home_screen\nMOVE_RIGHT (320 ms)"| HOME

    HOME -->|"btn_go_to_emissive_screen\nMOVE_LEFT (320 ms)"| EMI
    EMI -->|"emi_btn_go_to_home_screen\nMOVE_RIGHT (320 ms)"| HOME

    HOME -->|"btn_go_to_settings_screen\nOVER_TOP (320 ms)"| SET
    SET -->|"ATRAS (header_ctn_1)\nOUT_BOTTOM (320 ms)"| HOME
```

---

## 2. Unificación de `emissive_screen` en EEZ Studio

La pantalla del modo emisivo fue migrada desde la rama `firmware/emissive` del proyecto antecesor (`NUCLEO-F303_OPT4048_V2.0`) hacia [OPT4048_GUI.eez-project](../EEZ_Design/OPT4048_GUI/OPT4048_GUI.eez-project) mediante fusión controlada del JSON del proyecto:

1. **Compatibilidad de recursos:** Las fuentes base (`ABeeZee` y la nueva familia `Amiko` con glifos Latin-1 y `Δ` griego `U+0394`) y el bitmap del diagrama cromático (`img_cie_diagram`) se comparten entre ambas pantallas sin duplicar memoria Flash. Los íconos de `home_screen` (`icon_reflective_40x40.png`, `icon_emissive_40x40.png`, `icon_settings_28x28.png`) residen en [GUI/assets/icons/](../GUI/assets/icons/).
2. **Resolución de colisiones de UUID (`objID`):** Dado que `reflective_screen` originalmente se bifurcó de la pantalla `Main` emisiva, existían **151 `objID` duplicados**. Durante la fusión se regeneraron los **187 `objID`** de `emissive_screen` con UUIDv4 únicos (535 `objID` únicos en todo el proyecto, 0 colisiones).
3. **Resolución de colisiones en `objects_t` (`screens.h`):** EEZ Studio agrupa los punteros de los widgets de **todas** las pantallas dentro de un único `struct _objects_t` plano. Para evitar las **37 colisiones de nombres** (`bar_r`, `card_color`, `card_cie`, `cursor_cie_dot`, `btn_hold_live`, `footer_ctn`, etc.), todos los **61 widgets** de `emissive_screen` se prefijaron uniformemente con **`emi_`** (`emi_bar_r`, `emi_swatch_box`, `emi_lbl_lux_value`, `emi_bar_cct_static`, `emi_bar_cct_dynamic`, `emi_cursor_cie_dot`, `emi_btn_go_to_home_screen`, `emi_btn_calib_white`, `emi_btn_toggle_mode`, `emi_btn_hold_live`).

---

## 3. Arquitectura de Firmware en Modo Dual (`ColorMonitor`)

El cambio entre modos se diseñó siguiendo la arquitectura modular en capas (`OPT4048` → `ColorMonitor` → `UIManager`), sin reiniciar el bus I2C2 ni reconfigurar los registros hardware del sensor.

### 3.1. Principio de adquisición continua
El sensor `OPT4048` permanece siempre en conversión continua (`OPT4048_MODE_CONTINUOUS`, rango `OPT4048_RANGE_AUTO`, tiempo de integración configurado). En cada ciclo de `ColorMonitor_Task()`, `OPT4048_GetColorData()` entrega una lectura coherente (verificada por contador de muestra y CRC-4 por canal) con `X, Y, Z`, `Lux`, `x, y, z`, `CCT` y `sRGB`.

La bifurcación ocurre en el **pipeline de post-procesado** dentro de [color_monitor.c](../Core/Color_Monitor/color_monitor.c) según `hMon->mode`:

```mermaid
flowchart TD
    RAW["OPT4048_GetColorData()\n(X, Y, Z, Lux, x, y, z, CCT, sRGB)"]
    SW{"hMon->mode"}

    RAW --> SW

    SW -->|"COLOR_MONITOR_MODE_REFLECTIVE"| R1["1. Restar offset oscuridad K=(darkX, darkY, darkZ)"]
    R1 --> R2["2. Normalizar con blanco vectorial W=(whiteX, whiteY, whiteZ) -> D65"]
    R2 --> R3["3. Aplicar Matriz CCM 3x3 (s_ccm3x3)"]
    R3 --> R4["4. Calcular CIE (x, y, Y%), CIE L*a*b* y sRGB IEC 61966-2-1"]
    R4 --> R5["5. Pantone_FindClosest() sobre 3,656 entradas en Flash QSPI XIP"]

    SW -->|"COLOR_MONITOR_MODE_EMISSIVE"| E1["1. Tomar luz incidente cruda (sin K, sin W vectorial, sin CCM 3x3)"]
    E1 --> E2["2. Actualizar estadisticas historicas luxMin / luxMax"]
    E2 --> E3["3. Usar sRGB del driver OPT4048 (sRGB_LUM con whiteRefY o sRGB_CHR)"]
    E3 --> E4["4. Omitir busqueda Pantone (ahorro de CPU)"]
```

### 3.2. Tabla comparativa de ambos modos

| Aspecto | `COLOR_MONITOR_MODE_REFLECTIVE` | `COLOR_MONITOR_MODE_EMISSIVE` |
| :--- | :--- | :--- |
| **Propósito físico** | Medir reflectancia de objetos/superficies iluminados por LEDs internos (geometría 45°c:0°) | Medir luz emitida directamente por pantallas, focos, LEDs o iluminación ambiental |
| **Función interna** | `CM_ProcessColor()` | `CM_ProcessEmissiveColor()` |
| **Corrección `K` (oscuridad)** | Activa (`raw - dark`) | Desactivada |
| **Matriz `CCM 3×3`** | Conmutable en vivo desde `settings_screen` (`sw_ccm`, persistida en QSPI v2) | Desactivada |
| **Calibración de blanco** | `ColorMonitor_CalibrateWhite()`: vector 3 canales `W = (whiteX, whiteY, whiteZ)` + `whiteLux` hacia D65 | `ColorMonitor_CalibrateEmissiveWhite()`: luminancia escalar `emissiveWhiteRefY` (Lux) para `sRGB_LUM` |
| **Persistencia en QSPI (`0x7FE000`)** | **Sí** (`CM_CalibRecord_t` v2 `CMC2` con CRC-32; retrocompatible con v1 `CMC1`) | **No** (se mantiene aislada en RAM para no sobrescribir la calibración PTFE `W/K`) |
| **Modos sRGB** | Fijo D65 reflectivo (gamma IEC 61966-2-1) | Conmutable en vivo: `OPT4048_SRGB_MODE_LUMINANCE` (`LUM`) ↔ `OPT4048_SRGB_MODE_CHROMATICITY` (`CHR`) |
| **Log UART (`COM3`)** | `[OPT4048 #N] Lux=... \| Y=...% \| Lab=... \| #HEX \| Pantone: ...` | `[OPT4048-EMI #N] Lux=... (Min:.. Max:..) \| CCT=... K \| xy=(...) \| #HEX` |

### 3.3. Aislamiento de calibraciones y preparación para la PCB definitiva
- Al invocar `ColorMonitor_SetMode(hMon, COLOR_MONITOR_MODE_EMISSIVE)`:
  1. Se reinician las estadísticas `luxMin`/`luxMax` (`hMon->hasEmissiveStats = false`).
  2. Se restaura en el driver `OPT4048` el modo sRGB emisivo (`emissiveSrgbMode`) junto con su referencia escalar independiente (`emissiveWhiteRefY`, inicializada en `1000.0 Lux`).
- De esta forma, calibrar blanco en modo emisivo (`CAL. WHITE`) **nunca altera** los vectores `whiteX/Y/Z` ni `darkX/Y/Z` almacenados en la QSPI para el modo reflectivo.
- **Integración futura de hardware (PCB v2.0):** `ColorMonitor_SetMode()` es el punto único de control donde se añadirá el pin GPIO `LED_BOOST_EN` hacia el convertidor boost `TPS61040` (ver [Doc. 09](09_Seleccion_de_Componentes_e_ICs_PCB_Colorimetro_2_0.md)) para encender los 4 LEDs `Nichia 519A` exclusivamente en `COLOR_MONITOR_MODE_REFLECTIVE` y apagarlos por completo en `COLOR_MONITOR_MODE_EMISSIVE` o en `home_screen`.

---

## 4. Coordinación en `UIManager` y Controles Táctiles

El gestor de interfaz ([ui_manager.h](../Core/App_Manager/UI_Manager/ui_manager.h), [ui_manager.c](../Core/App_Manager/UI_Manager/ui_manager.c)) mantiene el estado de pantalla activa (`hUi->activeScreen`) y realiza **refresco reactivo selectivo**:

- **`SCREEN_ID_HOME_SCREEN`:** No actualiza widgets de telemetría (carga nula de renderizado y DMA en reposo).
- **`SCREEN_ID_REFLECTIVE_SCREEN`:** Solo actualiza los widgets reflectivos cuando `sampleCount` cambia y `!hUi->isHold`.
- **`SCREEN_ID_EMISSIVE_SCREEN`:** Solo actualiza los widgets `emi_*` cuando `sampleCount` cambia y `!hUi->isEmiHold` (estado de pausa independiente del modo reflectivo).
- **`SCREEN_ID_SETTINGS_SCREEN`:** Refresca los diagnósticos de hardware (`MCU MHz`, `OPT4048`, `FT6336U`, `W25Q64JV`, `Errores I2C2`, `Heap LVGL`) al entrar y cada `1 s` mientras permanece abierta.

### 4.1. Mapa de eventos táctiles

| Pantalla | Widget ID | Acción implementada |
| :--- | :--- | :--- |
| `home_screen` | `btn_go_to_reflective_screen` | `ColorMonitor_SetMode(REFLECTIVE)` → `reflective_screen` (`MOVE_LEFT`) |
| `home_screen` | `btn_go_to_emissive_screen` | `ColorMonitor_SetMode(EMISSIVE)` → `emissive_screen` (`MOVE_LEFT`) |
| `home_screen` | `btn_go_to_settings_screen` (`ABRIR`) | Refresca controles/diagnóstico → `settings_screen` (`OVER_TOP`) |
| `reflective_screen` | `btn_go_to_home_screen` (`ATRAS`) | Regresa a `home_screen` (`MOVE_RIGHT`) |
| `reflective_screen` | `btn_calib_w` (`Calib W`) | Calibración vectorial blanca D65 + guardado en QSPI `0x7FE000` (feedback `"W OK!"` 1.5 s) |
| `reflective_screen` | `btn_calib_k` (`Calib K`) | Calibración offset de oscuridad + guardado en QSPI `0x7FE000` (feedback `"K OK!"` 1.5 s) |
| `reflective_screen` | `btn_hold_live` (`LIVE`/`HOLD`) | Alterna `isHold`, cambia color del botón y badge `READY`/`HOLD` |
| `emissive_screen` | `emi_btn_go_to_home_screen` (`ATRAS`) | Regresa a `home_screen` (`MOVE_RIGHT`) |
| `emissive_screen` | `emi_btn_calib_white` (`CAL. WHITE`) | `ColorMonitor_CalibrateEmissiveWhite()` (feedback `"OK!"` 1.5 s) |
| `emissive_screen` | `emi_btn_toggle_mode` (`Modo: LUM`) | Alterna `sRGB_LUM` ↔ `sRGB_CHR` en `OPT4048` y sincroniza `emi_header_lbl_mode` |
| `emissive_screen` | `emi_btn_hold_live` (`LIVE`/`PAUSE`) | Alterna `isEmiHold`, cambia color del botón y badge `READY`/`HOLD` |
| `emissive_screen` | `emi_card_luminance` *(toque en tarjeta)* | Reinicia manualmente las estadísticas `Lux Min/Max` sin requerir un botón extra en el footer |
| `settings_screen` | `ATRAS` *(en `header_ctn_1`)* | Apaga `Test LEDs` si estaba activo y regresa a `home_screen` (`OUT_BOTTOM`) |
| `settings_screen` | `slider_brightness` (`10–100 %`) | Ajusta `TIM3_CH4` PWM (`PB1`) en tiempo real y programa guardado diferido en QSPI (`450 ms`) |
| `settings_screen` | `dropdown_conv_time`, `btn_conv_time_dec/inc` | Cambia en vivo `OPT4048_SetConvTime()` entre los 12 tiempos (`600 us..800 ms`), actualiza badge `4 ch:` y guarda en QSPI |
| `settings_screen` | `sw_ccm` | Activa/desactiva `CCM 3×3` en `ColorMonitor` y guarda en QSPI |
| `settings_screen` | `btn_test_leds_1` (`RST B/K`) | Borra calibración `W/K` preservando brillo/conv/CCM en QSPI (feedback `"OK!"` 1.5 s) |
| `settings_screen` | `btn_test_leds` (`Test LEDs 519A`) | Alterna estado `ON`/`OFF` (gancho listo para GPIO `LED_BOOST_EN` en PCB v2.0) |

### 4.2. Barra CCT perceptual (escala Mired)
En `emissive_screen`, la barra de temperatura de color usa dos `lv_slider` superpuestos:
- **`emi_bar_cct_static` (capa inferior):** Degradado horizontal de 3 paradas configurado en `UIManager_Init()` mediante `lv_grad_init_stops()`:
  - `0 %` (`frac = 0`, `2000 K`): Naranja cálido (`#EA6300`)
  - `65 %` (`frac = 166`, `5000 K`): Blanco neutro (`#FFFFFF`)
  - `100 %` (`frac = 255`, `25000 K`): Azul frío (`#3B82F6`)
- **`emi_bar_cct_dynamic` (capa superior):** Pista transparente (`LV_OPA_TRANSP` en `LV_PART_MAIN`) con indicador oculto y knob circular blanco posicionado en escala lineal de **Mired** ($\text{Mired} = 10^6 / \text{CCT}$) de `500 Mired` (`2000 K` → `0`) a `40 Mired` (`25000 K` → `1000`).

---

## 5. Diagnóstico y Corrección Visual de `bar_ref_coincidence` (y barras RGB)

Durante las pruebas en hardware se detectó que `bar_ref_coincidence` desaparecía por completo de la tarjeta `REF. PANTONE` al estar en reposo o con desviación alta.

### Causa raíz (dos factores combinados)
1. **Opacidad heredada del tema por defecto de LVGL (`LV_OPA_20`):**
   Al crear un `lv_slider` en EEZ Studio configurando únicamente `bg_color = 0x1E293B` en `LV_PART_MAIN` (sin definir explícitamente `bg_opa`), LVGL hereda el estilo `bg_color_primary_muted` de `lv_theme_default.c`, cuya opacidad es **`LV_OPA_20` (20 %)**. Al componer `#1E293B` al 20 % sobre el fondo de tarjeta `#12161F` resulta `#141A25` (diferencia de 1 LSB en verde y azul en RGB565), volviendo la pista vacía prácticamente invisible en la pantalla TFT.
2. **Indicador suprimido en `0 %` (`ΔE ≥ 10`):**
   En [pantone_lut.c](../Core/Color_Monitor/pantone_lut.c), `matchPct = clamp(100 - 10 · ΔE, 0, 100)`. Con `ΔE ≥ 10` (p. ej. oscuridad `Black 6`, `ΔE ≈ 10.4`), `matchPct = 0 %`; LVGL no dibuja indicadores con longitud `≤ 1 px` (`lv_bar.c`), dejando únicamente la pista invisible.

### Corrección aplicada en [ui_manager.c](../Core/App_Manager/UI_Manager/ui_manager.c)
En `UIManager_Init()` se fuerza `LV_OPA_COVER` (`255`) sobre `LV_PART_MAIN` en todas las barras de medición (`bar_r`, `bar_g`, `bar_b`, `bar_ref_coincidence`, `emi_bar_r`, `emi_bar_g`, `emi_bar_b`) y el rango explícito `0..100` en `bar_ref_coincidence`, mientras que en `emi_bar_cct_dynamic` se fuerza `LV_OPA_TRANSP` (`0`) para no atenuar el degradado CCT subyacente.

---

## 6. Persistencia QSPI v2 (`CMC2`) y Concurrencia DMA SPI1 / XIP

### 6.1. Registro persistente v2 (`0x7FE000`, 56 bytes)
El registro `CM_CalibRecord_t` evolucionó a **v2 (`magic = 0x434D4332` `"CMC2"`)** manteniendo lectura retrocompatible con registros v1 (`"CMC1"`):
- **Campos guardados:** `whiteX/Y/Z`, `darkX/Y/Z`, `whiteLux`, `darkLux`, `brightness` (`10–100 %`), `convTime` (`0..11`), `ccmEnabled` (`0/1`) y `crc32`.
- **Carga prioritaria al arranque:** `CM_LoadCalibFromQspi()` se ejecuta al inicio de `ColorMonitor_Init()`, **antes** de `OPT4048_Init()`. Así, incluso si el sensor `OPT4048` está desconectado durante pruebas de escritorio, el sistema restaura siempre el brillo PWM, `convTime`, `CCM` y la calibración `W/K` sin riesgo de sobrescribirla.
- **Widgets LVGL habilitados:** En [lv_conf.h](../Core/LVGL/lv_conf.h) se habilitaron `LV_USE_DROPDOWN`, `LV_USE_LINE` y `LV_USE_SWITCH` para soportar todos los controles de `settings_screen`.

### 6.2. Corrección de congelamiento al mover `slider_brightness`
Al arrastrar el slider de brillo, LVGL dispara transferencias DMA asíncronas (`SPI1 + DMA1_Stream0`). Invocar `Storage_XipRewriteSectorRam()` (que enmascara IRQs ~50 ms para borrar/programar el sector QSPI) directamente dentro del callback `LV_EVENT_RELEASED` mientras el DMA seguía activo podía bloquear el cierre de `lv_display_flush_ready()`.

**Solución robusta implementada:**
1. **Guardado diferido con antirrebote (`450 ms`):** `UI_SliderBrightness_EventHandler()` solo marca `s_brightnessSavePending = true`; la escritura real en QSPI se ejecuta en `UIManager_Task()` **después** de `LVGL_Port_Task()` y solo cuando `!hLcd.isDmaBusy`.
2. **Barrera `UI_WaitDmaIdle()`:** Todas las operaciones que escriben en QSPI (`brillo`, `convTime`, `CCM`, `RST B/K`, `Calib W/K`) esperan primero a que finalice cualquier transferencia `SPI1/DMA1_Stream0`.
3. **PWM sin reinicios redundantes:** `ST7796S_SetBacklight()` llama a `HAL_TIM_PWM_Start()` una sola vez (`isPwmStarted`) y actualiza exclusivamente `TIM3->CCR4` en cada ajuste.

---

## 7. Flujo de Compilación y Despliegue XIP (`App_XIP`)

Al realizar modificaciones gráficas en EEZ Studio existen dos pasos diferenciados:

1. **EEZ Studio (`Ctrl+B`):** únicamente regenera el código fuente C/H dentro de `Core/UI/`. **No** compila el firmware ni actualiza el binario `.bin`.
2. **CMake / VS Code (preset `App_XIP`):** compila los `.c` modificados, enlaza `STM32H750_Colorimeter_XIP.elf` y ejecuta el paso *post-build* `arm-none-eabi-objcopy` que regenera automáticamente `build/App_XIP/STM32H750_Colorimeter_XIP.bin`:
   ```powershell
   cmake --build build/App_XIP
   ```
3. **Flasheo en la QSPI `W25Q64JV` vía Bootloader UART:**
   ```powershell
   python Tools\flash_qspi.py --port COM5 --bin build\App_XIP\STM32H750_Colorimeter_XIP.bin
   ```

### Uso de memoria verificado (`App_XIP`, 4 pantallas activas + 3,656 Pantone + QSPI v2)

| Región de memoria | Usado | Disponible | Porcentaje |
| :--- | :---: | :---: | :---: |
| **FLASH externa QSPI XIP (`0x90000000`)** | `717,976 B` (`701.1 KB`) | `8,184 KB` | **8.57 %** |
| **AXI SRAM (`RAM`, `0x24000000`)** | `203 KB` | `512 KB` | **39.65 %** |
| **DTCMRAM (`0x20000000`)** | `15,256 B` | `128 KB` | **11.64 %** |
| **RAM_D2 (`0x30000000`, DMA SPI1)** | `19,200 B` | `288 KB` | **6.51 %** |
