# 08. Integración de LVGL v9.5.0 (Doble Buffer DMA), EEZ Studio y Catálogo Pantone (3,656) en QSPI XIP

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Placa base:** FANKE `FK750M1-VBT6 V1.1` (`STM32H750VBT6` @ 480 MHz + Winbond `W25Q64JV` 8 MB)  
**Rama de desarrollo:** `feature/lvgl-v9-and-pantone-ui`  
**Prerrequisitos documentales:**
- [04_Integracion_Display_ST7796S_SPI_DMA_STM32H750.md](./04_Integracion_Display_ST7796S_SPI_DMA_STM32H750.md)
- [06_Integracion_Sensor_OPT4048_I2C2_STM32H750.md](./06_Integracion_Sensor_OPT4048_I2C2_STM32H750.md)
- [07_Arquitectura_Bootloader_XIP_y_ExternalLoader_STM32H750.md](./07_Arquitectura_Bootloader_XIP_y_ExternalLoader_STM32H750.md)

---

## 1. Salto Arquitectónico: NUCLEO-F303RE vs. STM32H750VBT6 XIP

Al portar la interfaz reflectiva desde `NUCLEO-F303_OPT4048_V2.0` (`firmware/reflective`), se rediseñó la capa gráfica (`LVGL_Port`, `lv_conf.h` y mapa de RAM) para explotar la arquitectura multi-dominio del Cortex-M7 a 480 MHz:

| Recurso | `NUCLEO-F303RE` (Anterior) | `STM32H750VBT6` XIP (Actual) | Beneficio Directo |
| :--- | :--- | :--- | :--- |
| **Memoria de Programa** | `512 KB` Flash interna | **`8,184 KB` QSPI XIP (`0x90000000`)** | Espacio de sobra para Reflectivo + Emisivo + gráficos + fuentes |
| **Heap Dinámico LVGL** | `42 KB` en SRAM única (`64 KB`) | **`128 KB` en AXI SRAM D1 (`0x24000000`, `512 KB`)** | `3×` más memoria para múltiples pantallas y widgets, `0 B` en `DTCMRAM` |
| **Buffer de Display LVGL** | `1 × 10` líneas (`9.6 KB`), **bloqueante** | **`2 × 40` líneas (`76.8 KB`) en AXI SRAM D1 (`0x24000000`)** | **Doble buffer DMA asíncrono con L1 D-Cache @ 480 MHz** + `SCB_CleanDCache_by_Addr()` |
| **Transferencia SPI** | `ST7796S_DrawBitmap()` (CPU espera) | **`ST7796S_WriteBufferDMA()` (`DMA1_Stream0` + `EOT`)** | CPU @ 480 MHz dibuja el buffer B mientras DMA envía el buffer A |
| **Catálogo Pantone** | `3,656` entradas (`104.6 KB`) en Flash | **`3,656` entradas (`104.6 KB`) en QSPI XIP + D-Cache** | Búsqueda CIE76 $\Delta E$ acelerada por caché L1 y FPU doble/simple |

---

## 2. Mapa de Memoria RAM Multi-Dominio del `STM32H750` en Ejecución LVGL

```mermaid
flowchart TD
    subgraph DTCM["DTCMRAM (0x20000000 — 128 KB, acceso 0-wait CPU)"]
        STK["Pila 8 KB, variables HAL, handles hStorage/hColorMonitor/hUi"]
    end

    subgraph AXI["RAM AXI D1 (0x24000000 — 512 KB, Cacheable L1 @ 480 MHz)"]
        HEAP[".axi_sram: work_mem_int (128 KB)<br/>Heap TLSF de LVGL (LV_ATTRIBUTE_LARGE_RAM_ARRAY)"]
        B1[".axi_sram: s_dispBuf1 (480×40×2 = 38,400 B)"]
        B2[".axi_sram: s_dispBuf2 (480×40×2 = 38,400 B)"]
    end

    subgraph D2["RAM_D2 (0x30000000 — 288 KB, MPU Región 2 Non-Cacheable 256 KB)"]
        B3[".dma_buffer: s_hmiDmaBuffer (19,200 B)"]
    end

    subgraph QSPI["W25Q64JV QSPI XIP (0x90000000 — 8,184 KB, MPU Región 1 Cacheable)"]
        CODE["App XIP (-O2) + LVGL v9.5.0 + EEZ Studio + Pantone 3,656 LUT"]
    end

    HEAP -->|"Cortex-M7 renderiza en L1 D-Cache"| B1
    B1 -->|"SCB_CleanDCache_by_Addr() -> DMA1_Stream0"| SPI1["SPI1 @ 25 MHz -> ST7796S"]
    QSPI -->|"I-Cache / D-Cache 32 KB"| AXI
```

### Detalles clave de implementación

1. **Heap de LVGL en AXI SRAM sin tocar el código fuente de LVGL ([lv_conf.h](../Core/LVGL/lv_conf.h)):**
   - `#define LV_MEM_SIZE (128 * 1024U)`
   - `#define LV_ATTRIBUTE_LARGE_RAM_ARRAY __attribute__((section(".axi_sram"), aligned(32)))`
   - En [STM32H750xx_QSPI_XIP.ld](../XIP_App/STM32H750xx_QSPI_XIP.ld), la sección `.axi_sram (NOLOAD)` mapea `work_mem_int` directamente al inicio de `RAM` (`0x24000000`).

2. **Doble buffer DMA asíncrono con aceleración L1 D-Cache ([lvgl_port.c](../Core/HMI/LVGL_Port/lvgl_port.c)):**
   - Inicialmente se alojaron en `RAM_D2` *Non-Cacheable*, pero el renderizado *read-modify-write* de LVGL (fuentes *anti-aliased*, tarjetas redondeadas y diagrama CIE) penalizaba el acceso sin caché a través del puente D1→D2.
   - Al mover `s_dispBuf1` y `s_dispBuf2` (`38,400 B` cada uno, alineados a 32 B) a **AXI SRAM D1 (`.axi_sram @ 0x24000000`, Cacheable L1 @ 480 MHz)** y ejecutar `SCB_CleanDCache_by_Addr()` alineado a líneas de 32 B justo antes de `ST7796S_WriteBufferDMA()`, se combina la máxima velocidad de renderizado en CPU con coherencia estricta para `DMA1_Stream0`.
   - `disp_flush_cb()` fija la ventana (`CASET`/`RASET`), limpia el D-Cache del área a transferir y dispara `ST7796S_WriteBufferDMA()` sin bloquear al CPU.
   - Al terminar la trama SPI (`DMA1_Stream0_IRQHandler` → `SPI1_IRQHandler EOT`), [main_xip.c](../XIP_App/main_xip.c) llama a `HMI_Manager_SPI_TxCpltCallback()` (sube `LCD_CS = HIGH`) y enseguida a `LVGL_Port_FlushComplete()` (invoca `lv_display_flush_ready(s_pDisplay)`).

3. **Optimización de rendimiento XIP (`RelWithDebInfo` `-O2 -g3` + refresco reactivo):**
   - El preset `App_XIP` compila con `RelWithDebInfo` (`-O2 -g3`), reduciendo el binario de `625,852 B` (`-O0`) a **`512,084 B`** y minimizando *misses* en la I-Cache de 16 KB sobre QSPI.
   - `UIManager_Task()` actualiza los 18 widgets de LVGL de forma **reactiva** solo cuando `hColor->sampleCount` incrementa (`5 Hz`, sincronizado a `4 × 50 ms = 200 ms` del OPT4048) o cuando el usuario pulsa `MEDIR`, con `LV_OBJ_STYLE_CACHE = 1`, `LV_DRAW_BUF_ALIGN = 32` y sin `HAL_Delay(5U)` en el bucle principal.

4. **Persistencia no volátil de `Calib W/K` desde modo XIP vía `.RamFunc` ([storage_manager.c](../Core/Storage_Manager/storage_manager.c)):**
   - Para grabar el registro `CM_CalibRecord_t` (40 B con Magic `"CMC1"` + CRC-32) en el penúltimo sector **`0x7FE000`** de la `W25Q64JV` mientras la aplicación ejecuta desde `0x90000000`, se implementó `Storage_XipRewriteSectorRam()` con `__attribute__((section(".RamFunc"), noinline, aligned(4)))`.
   - El enlazador [STM32H750xx_QSPI_XIP.ld](../XIP_App/STM32H750xx_QSPI_XIP.ld) reubica la rutina en **`DTCMRAM` (`0x200001E0`, 0 estados de espera @ 480 MHz)**; el desensamblado (`arm-none-eabi-objdump`) verifica **cero llamadas `bl`/`blx` hacia Flash externa**.
   - **Hallazgo real en silicio (STM32H750 RM0433 §21.5.1):** al abortar *Memory-Mapped* con datos pendientes en la FIFO de *prefetch* (`SR = 0x00001E22` → `FLEVEL = 30 B`, `TCF = 1`, `CR.ABORT = 0`), el bit `SR.BUSY` permanece en `1` hasta vaciar la FIFO deshabilitando brevemente `QUADSPI->CR &= ~QUADSPI_CR_EN`, limpiando `CCR.FMODE` y reactivando `QUADSPI->CR |= QUADSPI_CR_EN`.
   - Secuencia atómica de 8 pasos (~55 ms, **verificada en silicio tras `RESET` físico**): copia `pData` al stack en `DTCMRAM` → guarda `QUADSPI->{CR,ABR,CCR}` → deshabilita IRQs (`PRIMASK`) → cierra MPU Región 1 → `ABORT` + ciclo `EN=0/EN=1` (vacía FIFO XIP) → `0x06` + `0x20` (Sector Erase 4 KB) + Auto-Poll `BUSY=0` → `0x06` + `0x02` (Page Program) + Auto-Poll `BUSY=0` → restaura `0xEB` Quad I/O XIP → reabre MPU Región 1 → invalida L1 D-Cache (`SCB->DCIMVAC`) en `0x907FE000` → rehabilita IRQs → verifica byte a byte con `memcmp()`.
   - Verificado en hardware: `[QSPI-CALIB] Guardado y verificado en W25Q64JV @ 0x7FE000 (W:1 K:1)` y tras `RESET` físico: `[QSPI-CALIB] Calibracion restaurada (W:1 K:1) | W=(360.8, 338.3, 316.9) | K=(0.048, 0.053, 0.009)`.
   - Incluye guarda de dirección mínima `SM_XIP_MIN_SAFE_ADDR (0x700000)` para proteger siempre la aplicación; además `Tools/flash_qspi.py` solo borra desde `0x000000` hasta el tamaño de la App (~`0x080000`), por lo que la calibración en `0x7FE000` sobrevive a apagados, reinicios y futuros flasheos de firmware.

5. **Pantallas EEZ Studio portadas (`EEZ_Design/` + `GUI/` + `Core/UI/`):**
   - Se trajo el proyecto editable completo de EEZ Studio (`EEZ_Design/OPT4048_GUI.eez-project`) junto con `GUI/assets/` y `GUI/fonts/` para que puedas abrirlo en EEZ Studio y diseñar nuevas pantallas (por ejemplo, menú principal y modo Emisivo) manteniendo la generación directa hacia `Core/UI/`.

---

## 3. Bitácora de Compilación y Verificación en Hardware

### 3.1 Compilación (`App_XIP` `RelWithDebInfo` `-O2 -g3` — `0 errores`, 408 módulos enlazados)

| Región de Memoria | Utilizado (`-O2`) | Capacidad Total | Porcentaje | Contenido |
| :--- | :---: | :---: | :---: | :--- |
| **`FLASH` (QSPI XIP `0x90000000`)** | **`516,780 B`** (`504.7 KB`) | `8,184 KB` | **`6.17 %`** | LVGL v9.5.0 + EEZ Studio + CIE 1931 + 5 fuentes + **3,656 Pantone LUT** + HAL TIM3 PWM + drivers (**93.83 % libre**) |
| **`DTCMRAM` (`0x20000000`)** | `14,528 B` | `128 KB` | `11.08 %` | Pila (`8 KB`), handles (`htim3`, `hStorage`, `hColorMonitor`, `hUi`) y `.RamFunc` (`Storage_XipRewriteSectorRam @ 0x200001E0`) |
| **`RAM` AXI D1 (`0x24000000`)** | **`203 KB`** (`207,872 B`) | `512 KB` | **`39.65 %`** | Heap TLSF LVGL (`128 KB`) + Doble buffer DMA LVGL (`2 × 38,400 B`), cacheable L1 con `CleanDCache` |
| **`RAM_D2` (`0x30000000`)** | **`19,200 B`** | `288 KB` | **`6.51 %`** | `s_hmiDmaBuffer` (`19,200 B`) para primitivas directas `HMI_Manager` (MPU Región 2 *Non-Cacheable*) |
| **`RAM_D3` / `ITCMRAM`** | `0 B` | `64 KB` / `64 KB` | `0.00 %` | Libres |

### 3.2 Prueba en silicio (`Bootloader` → `App_XIP @ 0x90000000` — Verificado en hardware)

Salida real capturada por consola serial (`USART1` a `115200 8N1`) sobre **FANKE FK750M1-VBT6 V1.1**:

```text
[BOOT] Saltando a App XIP @ 0x90000000 (SP=0x20020000, Reset=0x9000666D)...

==================================================
  STM32H750 Colorimeter 2.0 [XIP @ 0x90000000]    
  LVGL v9.5.0 + EEZ Studio + Pantone 3656 LUT     
  SYSCLK: 480 MHz | I-Cache=1 | D-Cache=1       
==================================================

[STORAGE] Adjuntado en modo XIP activo (0x90000000, 8 MB via Bootloader)
[OPT4048] OK | DeviceID=0x0821 | Addr=0x44 | Pantone=3656 | CCM 3x3=ON | Periodo=200 ms
[HMI] OK | Resolucion: 480x320 | IPS=1 | Orden=BGR | DMA Buf @ 0x30000000 (19200 B)
[HMI] OK | FT6336U listo | ChipID(0xA3)=0x64 | FirmID(0xA6)=0x12 | VendID(0xA8)=0x11
[LVGL] Port H750 listo | Doble DMA AXI (D-Cache) @ 0x24009600 & 0x24000000 (2x38400 B)
LVGL MEM: Total=127764, Free=107864, Used=19900 (16%)
UI INFO: Display ST7796S e interfaz EEZ/LVGL inicializados correctamente.
[OPT4048 #220] Lux= 4008.6 | Y=99.9% | Lab=(100.0,+0.2,+0.2) | #FFFFFF | Pantone: 11-0601
[OPT4048 #472] Lux= 2748.6 | Y=69.8% | Lab=(86.9,+3.2,+54.4) | #FFD570 | Pantone: PMS 134 (dE=0.94, 91%)
```

**Hitos confirmados en silicio:**
- **LVGL v9.5.0 + EEZ Studio corriendo 100 % desde QSPI XIP (`0x90000000`) con `-O2`:** Heap AXI SRAM de `128 KB` con solo `19,900 B` (`16 %`) usados para la pantalla completa reflectiva (`107,864 B` libres para futuras pantallas).
- **Doble buffer DMA en AXI SRAM cacheable verificado:** `0x24009600` y `0x24000000` (`2 × 38,400 B`), coherente con `I-Cache=1`, `D-Cache=1` y `SCB_CleanDCache_by_Addr()`.
- **Botones táctiles y catálogo Pantone (3,656 entradas) activos:** `Calib K`, `Calib W`, diagrama CIE 1931 y búsqueda $\Delta E$ (`PMS 134` con `dE=0.94`, `91%`) operando en tiempo real.

---

## 4. Flujo de Compilación en VS Code (Selección de Preset CMake) y Flasheo UART

> [!IMPORTANT]
> **Error frecuente (`region 'FLASH' overflowed by ... bytes`):** Si en VS Code presionas *Build* y aparece un desbordamiento sobre `128 KB` con `STM32H750xx_FLASH.ld`, significa que **CMake Tools** tiene seleccionado el preset **`Debug`** (o `Release`) en lugar de **`App_XIP`**. Una vez integrados LVGL v9.5.0, las fuentes y el catálogo Pantone (`104.6 KB`), la aplicación ya no cabe en la Flash interna de `128 KB` (reservada exclusivamente para el `Bootloader`) y debe compilarse siempre con el preset **`App_XIP`**.

### 4.1 Cómo seleccionar el preset correcto en VS Code
1. En la barra inferior de estado de **VS Code (CMake Tools)**, o abriendo la paleta de comandos (`Ctrl+Shift+P`):
   - Ejecuta **`CMake: Select Configure Preset`** → elige **`App_XIP`**.
   - Ejecuta **`CMake: Select Build Preset`** → elige **`App_XIP`**.
2. A partir de ese momento, cada vez que compiles desde VS Code (`F7` o botón *Build*), se construirá automáticamente `build/App_XIP/STM32H750_Colorimeter_XIP.bin` con optimización **`-O2 -g3`** (`RelWithDebInfo`) contra `XIP_App/STM32H750xx_QSPI_XIP.ld` (`8,184 KB` @ `0x90000000`).

### 4.2 Referencia rápida de presets en `CMakePresets.json`

| Preset CMake | Destino / Linker | Tamaño de Flash | Uso recomendado |
| :--- | :--- | :---: | :--- |
| **`App_XIP`** *(diario)* | `XIP_App/STM32H750xx_QSPI_XIP.ld` (`0x90000000`) | `8,184 KB` | **Desarrollo diario** del colorímetro (LVGL + EEZ + Pantone + OPT4048). Se graba por UART con `Tools/flash_qspi.py`. |
| **`Bootloader`** | `STM32H750xx_FLASH.ld` (`0x08000000`) | `128 KB` | Solo si se modifica el cargador XIP (`Bootloader/`). Se graba una sola vez por ST-LINK (`STM32CubeProgrammer`). |
| **`ExternalLoader`** | `ExternalLoader/linker_stldr.ld` (`0x24000004`) | AXI SRAM | Genera el plugin `.stldr` para programar la `W25Q64JV` desde `STM32CubeProgrammer`. |
| `Debug` / `Release` | `STM32H750xx_FLASH.ld` (`0x08000000`) | `128 KB` | Legado para pruebas mínimas sin LVGL ni catálogo Pantone (**no usar** con la aplicación completa). |

### 4.3 Flasheo incremental de `App_XIP` por UART (preservando `Calib W/K`)
Con el monitor serial de `COM5` cerrado, ejecuta desde la raíz `D:\STM32_Projects\STM32H750VBTx_Colorimeter`:

```powershell
python Tools\flash_qspi.py --port COM5 --bin build\App_XIP\STM32H750_Colorimeter_XIP.bin
```

1. Al ver `Esperando Bootloader en modo 'QFLH'`, presiona el botón **`RESET`** en la tarjeta `FK750M1-VBT6`.
2. El script borra únicamente los bloques ocupados por la imagen desde `0x000000` (~`514 KB`), valida el **CRC-32 global** y salta automáticamente a `0x90000000`.
3. El sector reservado de calibración **`0x7FE000`** (al final de los 8 MB) **permanece intacto**, por lo que `Calib K` y `Calib W` se conservan tras apagar la placa o flashear nuevas versiones de `App_XIP`.

---

## 5. Control de Backlight por PWM Hardware (`TIM3_CH4` en `PB1`) y Estabilidad del `OPT4048`

### 5.1 Configuración de `TIM3_CH4` (STM32CubeMX + Firmware `App_XIP`)
Para regular el brillo del display `ST7796S` sin saturar el entorno óptico en mediciones reflectivas (replicando el `85 %` del proyecto `NUCLEO-F303RE`), se migró el pin `PB1` (`LCD_BL`) de salida GPIO digital a función alternativa **`AF2` (`TIM3_CH4`)**:

- **Reloj de entrada de `TIM3` (APB1 Timer Clock):** `240 MHz` (`SYSCLK = 480 MHz`, `HCLK = 240 MHz`, `PCLK1 = 120 MHz`, multiplicador hardware de timer `×2`).
- **Parámetros configurados en [tim.c](../Core/Src/tim.c):**
  - `Prescaler (PSC)` = `240 - 1` (`239`) → reloj del contador = `1 MHz`.
  - `Counter Period (ARR)` = `1000 - 1` (`999`) → frecuencia PWM = **`1 kHz`** con resolución de **1,000 pasos (`0.1 %`)**.
  - `OCMode` = `TIM_OCMODE_PWM1`, `OCPolarity` = `TIM_OCPOLARITY_HIGH`, `Pulse` inicial = `0`.
- **Integración por capas:**
  - [main_xip.c](../XIP_App/main_xip.c): invoca `MX_TIM3_Init()` durante el arranque del `App_XIP`.
  - [board_config.c](../Core/Board_Config/board_config.c) y [board_config.h](../Core/Board_Config/board_config.h): enlazan `g_boardLcdConfig.pHTimBl = &htim3`, `channelBl = TIM_CHANNEL_4` y `BOARD_UI_DEFAULT_BRIGHTNESS = 85U`.
  - [ST7796S.c](../Core/HMI/Display/ST7796S.c): aprovecha la ruta `#ifdef HAL_TIM_MODULE_ENABLED` ya existente en `ST7796S_SetBacklight()` para calcular `CCR4 = (ARR × brightnessPercent) / 100` y arrancar `HAL_TIM_PWM_Start()`.

### 5.2 Integración del `OPT4048` y Telemetría de Calibración
- En [board_config.c](../Core/Board_Config/board_config.c), `g_boardColorConfig.convTime` se ajustó a **`OPT4048_CONV_TIME_200_MS`** (`4 × 200 ms = 800 ms` por trama completa de 4 canales, idéntico a `NUCLEO-F303RE`), reduciendo el ruido de lectura a `< 0.03 %`.
- En [color_monitor.c](../Core/Color_Monitor/color_monitor.c), `ColorMonitor_CalibrateWhite()` y `ColorMonitor_CalibrateDark()` imprimen ahora el valor exacto de **`Lux`** junto a los vectores crudos `W=(X, Y, Z)` y `K=(X, Y, Z)` para auditar instantáneamente la salud óptica y eléctrica durante cada calibración.

---

## 6. Hallazgo Crítico de Integridad de Alimentación (PSRR del `OPT4048`) y Decisiones para la PCB Personalizada

### 6.1 Diagnóstico Experimental en Banco (Prueba de Bisección `F303` vs. `FK750M1`)
Al migrar el **mismo cabezal óptico 3D** (4× `Nichia 519A 5700K R9080` a `15 V / 38–39 mA`, mismo bloque de PTFE, mismas postales Pantone y archivos `OPT4048.c`, `OPT4048.h`, `pantone_lut.c` y `s_ccm3x3` **idénticos byte a byte por hash MD5**), se observó inicialmente que la `FK750M1-VBT6` leía colores desaturados, `+22 %` más `Lux` en blanco, el doble de reflectancia en negro (`19-4305`), oscilación en `a*` y errores esporádicos `Cod: 0x02` en `I2C2`.

La prueba cruzada en banco aisló la causa raíz al **100 %**:

| Condición de Prueba (mismo cabezal, LEDs, PTFE y código) | Voltaje en `OPT4048` | `PTFE` (`Calib W`) | Vector `W` crudo `(X, Y, Z)` | `19-4305` (Negro) | `PMS 100` ($L^*, a^*, b^*$) | Match `PMS 100` |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **`FK750M1` — TFT conectada en `3.3 V`** | `3.18–3.20 V` *(oscilante)* | `4364.2 Lux` *(±30)* | `(393.2, 373.7, 345.0)` | `Y = 7.2 %` (`~305 Lux`) | `(95.8, -6.3, +45.9)` | `PMS 601` *(error)* |
| **`FK750M1` — TFT desconectada de `3.3 V`** | `~3.20 V` | `4202.1 Lux` | — | — | `(95.4, -8.3, +51.9)` | `12-0740` *(parcial)* |
| **`FK750M1` — `OPT4048` con `3.30 V` limpio (TFT activa)** | **`3.30 V` limpio** | **`3632.5 Lux`** *(±0.5)* | **`(307.5, 313.2, 245.6)`** | — | **`(93.8, -7.5, +63.5)`** | **`PMS 100` (9/9 exacto)** |
| **Referencia `NUCLEO-F303RE`** | `3.30 V` limpio | `3590.5 Lux` | — | `Y = 3.7 %` (`128.4 Lux`) | `(96.1, -7.5, +65.9)` | **`PMS 100` exacto** |

> [!WARNING]
> **Causa física raíz (Integridad de Alimentación / PSRR):**
> El `OPT4048` integra corrientes de fotodiodo del orden de **picoamperios** consumiendo apenas **`24 µA`** desde `VDD`. En la `FK750M1-VBT6`, el regulador de `3.3 V` compartía el mismo riel con el **Cortex-M7 @ `480 MHz`**, la **Flash QSPI XIP @ `60 MHz`** y la **pantalla TFT `ST7796S` de `3.5"`** (`3.18–3.20 V` con fuerte rizado de alta frecuencia). Ese ruido se rectificaba en el *front-end* analógico del `OPT4048`, inyectando un offset fantasma masivo (`+85.7` en `X`, `+60.5` en `Y` y **`+99.4` / `+40 %` falso en el canal azul `Z`**) que lavaba toda la cromaticidad y duplicaba el brillo del negro. Al aislar `VDD` del `OPT4048` con `3.30 V` limpios, la repetibilidad volvió a **`0.02–0.03 %`** (`±0.5 Lux` en `3007.6 Lux`) y `PMS 100` clavó en 9 de 9 muestras consecutivas **aun con la pantalla TFT encendida y el touch activo**.

### 6.2 Decisiones de Diseño de Hardware para la PCB Personalizada (`STM32H750 Colorimeter 2.0`)

Para garantizar precisión metrológica desde la primera revisión de la PCB, se adopta una **arquitectura de alimentación con doble LDO (`2× TLV75733PDRVR`, `WSON-6 2×2 mm`, `1 A`, estable hasta `0 mA`)**:

| Riel en PCB | Regulador / Fuente | Cargas Conectadas | Justificación de Ingeniería |
| :--- | :--- | :--- | :--- |
| **`5V_IN`** | USB / etapa de entrada | Entrada de ambos `TLV75733PDRVR` + **LEDs de Backlight del TFT** | Alimentar el backlight desde `5 V` con un MOSFET N-channel controlado por `PB1 (TIM3_CH4)` saca `~100–150 mA` de conmutación PWM y `~0.25 W` de calor fuera del regulador digital `3V3_DIG`. |
| **`3V3_DIG`** | **LDO #1 (`TLV75733PDRVR`)** | `STM32H750VBT6` (`VDD`), `W25Q64JV`, `FT6336U`, lógica del `ST7796S` | Disipa `~0.30–0.35 W` (`ΔT ≈ 22–26 °C` con vías térmicas en el *pad* expuesto del `WSON-6`), aislando todos los picos $di/dt$ digitales. |
| **`3V3_OPT`** | **LDO #2 (`TLV75733PDRVR`)** | **`OPT4048`** + `VDDA`/`VREF+` del `STM32H750VBT6` | Consolidación de BOM (mismo número de parte `TLV75733PDRVR`), arranque sincronizado atando ambos pines `EN` a `5V_IN` y aislamiento total frente al riel digital. |

**Reglas obligatorias de esquemático y layout PCB:**
1. **Filtro RC local pegado al `OPT4048`:** colocar **`47 Ω` en serie** desde `3V3_OPT` hacia `VDD` del `OPT4048` + capacitores cerámicos **`10 µF` + `100 nF`** (`X7R`) lo más cerca posible del pin `VDD`/`GND` del sensor. Con `I_DD = 24 µA`, la caída DC es de apenas `1.1 mV`, logrando una atenuación adicional `> 60 dB` en frecuencias de MHz. *(En pruebas de banco sobre protoboard, `100 Ω + 10 µF + 100 nF` ofrece `f_c ≈ 160 Hz` con solo `2.4 mV` de caída).*
2. **Integridad del bus `I2C2` (`PB10`/`PB11`):** referenciar las resistencias *pull-up* (`2.2 kΩ – 4.7 kΩ`) a **`3V3_OPT`** e intercalar resistencias serie de **`33–47 Ω`** junto a los pines del `STM32H750` para amortiguar flancos rápidos y eliminar errores `Cod: 0x02`.
3. **Plano `GND` único continuo con partición física de zonas:** mantener un plano de tierra sólido sin cortes, ubicando el `LDO #2` y el `OPT4048` en una zona físicamente apartada de las corrientes de retorno del MCU, la QSPI, el backlight PWM y los 4 LEDs `Nichia 519A`.
