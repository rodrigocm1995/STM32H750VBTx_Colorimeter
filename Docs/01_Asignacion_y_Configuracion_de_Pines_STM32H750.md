# Guía de Asignación y Configuración de Pines — Colorímetro 2.0 (`STM32H750VBT6`)

**Proyecto:** `STM32H750VBTx_Colorimeter`  
**Placa de Desarrollo Base:** FANKE **FK750M1-VBT6 V1.1** (para pruebas y migración a PCB definitiva)  
**MCU:** STMicroelectronics **STM32H750VBT6** (ARM Cortex-M7 @ 480 MHz, LQFP-100, 128 KB Flash interna + 1 MB SRAM)  
**Memoria Externa Integrada:** Winbond **W25Q64JV** (8 MB / 64 Mbit QUADSPI NOR Flash, SOIC-8)  
**Periféricos del Colorímetro:** Display TFT 3.5" **ST7796S** (SPI + DMA), Touch **FT6336U** (I2C) y Sensor Colorimétrico **TI OPT4048** (I2C)  
**Toolchain / Firmware Base:** STM32CubeMX `6.18.1` / `STM32Cube FW_H7 V1.13.1` / CMake + GCC  
**Fuentes Auditadas:** [`STM32H750VBTx_Colorimeter.ioc`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/STM32H750VBTx_Colorimeter.ioc), [`Core/Src/quadspi.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/quadspi.c), [`Core/Src/spi.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/spi.c), [`Core/Src/i2c.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/i2c.c), [`Core/Src/usart.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/usart.c) y [`Core/Src/main.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/main.c)

---

## 1. Verificación de Ajustes Aplicados en STM32CubeMX

Todos los ajustes críticos identificados en la revisión inicial del `.ioc` fueron aplicados y verificados en el código regenerado:

| Prioridad | Periférico | Estado Verificado en Código Regenerado | Resultado |
| :---: | :--- | :--- | :---: |
| **CRÍTICA** | **`QUADSPI` vs `I2C1`** | `QUADSPI_BK1_NCS → PB6` (`AF10`, [`quadspi.c:114-119`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/quadspi.c#L114-L119)); `I2C1_SCL/SDA → PB8/PB9` (`AF4`, [`i2c.c:98-103`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/i2c.c#L98-L103)). | **Verificado ✅** |
| **CRÍTICA** | **`QUADSPI`** (`quadspi.c:40-49`) | `ClockPrescaler = 3` (`60 MHz`), `FifoThreshold = 4`, `SampleShifting = HALFCYCLE`, `FlashSize = 22` (`8 MB`), `ChipSelectHighTime = 4_CYCLE`, 6 pines en `VERY_HIGH`. | **Verificado ✅** |
| **ALTA** | **`SPI1`** (`spi.c:41-62, 110-115`) | `PA5/PA6/PA7` en `VERY_HIGH`, `NSSPMode = DISABLE`, `MasterKeepIOState = ENABLE`, `BaudRatePrescaler = 4` (`25 MHz`), `DMA1_Stream0` enlazado a `SPI1_TX`. | **Verificado ✅** |
| **MEDIA** | **Consola / Proyecto** | `USART1` activo en `PA9/PA10` @ `115200 8N1` ([`usart.c:41-46`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/usart.c#L41-L46)), archivos `.c/.h` separados (`CoupleFile = true`) y `StackSize = 0x2000` (`8 KB`). | **Verificado ✅** |

> [!NOTE]
> **Detalle menor detectado en [`quadspi.c:121`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/quadspi.c#L121):** Al mover `PB6` desde `I2C1_SCL` hacia `QUADSPI_BK1_NCS`, CubeMX conservó la línea residual `HAL_I2CEx_EnableFastModePlus(SYSCFG_PMCR_I2C_PB6_FMP);`. No impide que la QSPI funcione (solo incrementa la capacidad de drenado del driver de `PB6`), pero puedes desmarcar *Fast Mode Plus* en `System Core → GPIO → PB6` cuando vuelvas a abrir CubeMX para dejar `quadspi.c` totalmente limpio. También, cuando quieras, puedes subir la prioridad de `DMA1_Stream0` de `LOW` a `HIGH`.

---

## 2. Mapa Maestro de Pines del `STM32H750VBT6` (LQFP-100)

Esta es la asignación **definitiva y libre de colisiones** diseñada para la placa **FK750M1-VBT6 V1.1** (y replicable 1:1 en tu PCB Colorímetro 2.0):

### 2.1. Memoria Externa Winbond `W25Q64JV` (`QUADSPI` Bank 1 — Fijo en Hardware)

Pines **verificados físicamente por continuidad** en la FK750M1-VBT6 (reservar exclusivamente para la Flash externa):

| Pin W25Q64JV (SOIC-8) | Señal Flash | Pin STM32H750 | Función CubeMX | AF | Velocidad GPIO | Pull |
| :---: | :--- | :---: | :--- | :---: | :---: | :---: |
| Pin 1 *(punto)* | `/CS` | **`PB6`** | `QUADSPI_BK1_NCS` | `AF10` | `Very High` | `No Pull` *(pull-up externo 10 kΩ en placa)* |
| Pin 2 | `DO (IO1)` | **`PD12`** | `QUADSPI_BK1_IO1` | `AF9` | `Very High` | `No Pull` |
| Pin 3 | `/WP (IO2)` | **`PE2`** | `QUADSPI_BK1_IO2` | `AF9` | `Very High` | `No Pull` |
| Pin 4 | `GND` | `GND` | Tierra común | — | — | — |
| Pin 5 | `DI (IO0)` | **`PD11`** | `QUADSPI_BK1_IO0` | `AF9` | `Very High` | `No Pull` |
| Pin 6 | `CLK` | **`PB2`** | `QUADSPI_CLK` | `AF9` | `Very High` | `No Pull` |
| Pin 7 | `/HOLD (IO3)` | **`PD13`** | `QUADSPI_BK1_IO3` | `AF9` | `Very High` | `No Pull` |
| Pin 8 | `VCC` | `3.3 V` | Alimentación + `100 nF` | — | — | — |

### 2.2. Display TFT 3.5" `ST7796S` (`SPI1` + `DMA1_Stream0` + Control GPIO)

| Pin MCU | Etiqueta (`User Label`) | Función / Periférico | Modo / Configuración | Velocidad GPIO | Notas |
| :---: | :--- | :--- | :--- | :---: | :--- |
| **`PA5`** | — | `SPI1_SCK` (`AF5`) | `Alternate Function Push-Pull` | **`Very High`** | Reloj SPI @ **25.0 MHz** (`PLL2P=100 MHz / 4`) |
| **`PA6`** | — | `SPI1_MISO` (`AF5`) | `Alternate Function Push-Pull` | **`Very High`** | Lectura opcional de registros/ID del ST7796S |
| **`PA7`** | — | `SPI1_MOSI` (`AF5`) | `Alternate Function Push-Pull` | **`Very High`** | Datos y píxeles RGB565 hacia ST7796S vía DMA1 |
| **`PC4`** | **`LCD_CS`** | `GPIO_Output` | Push-Pull, inicial `High` recomendado | `High` | Chip Select manual (activo en bajo) |
| **`PC5`** | **`LCD_DC`** | `GPIO_Output` | Push-Pull, inicial `Low` | `High` | Data (`1`) / Command (`0`) |
| **`PB0`** | **`LCD_RST`** | `GPIO_Output` | Push-Pull, inicial `High` | `Low` | Reset hardware del ST7796S (activo en bajo) |
| **`PB1`** | **`LCD_BL`** | `GPIO_Output` *(o `TIM3_CH4` PWM)* | Push-Pull *(o PWM 1–5 kHz)* | `Low` | Encendido/brillo de retroiluminación |

### 2.3. Buses I2C Separados: Touch `FT6336U` (`I2C1`) y Sensor `OPT4048` (`I2C2`)

| Pin MCU | Etiqueta (`User Label`) | Función / Periférico | Modo / Configuración | Velocidad GPIO | Notas |
| :---: | :--- | :--- | :--- | :---: | :--- |
| **`PB8`** *(mover desde PB6)* | — | `I2C1_SCL` (`AF4`) | `Alternate Function Open-Drain` | `Low/High` | Bus dedicado **Touch `FT6336U` (`0x38`)** |
| **`PB9`** *(mover desde PB7)* | — | `I2C1_SDA` (`AF4`) | `Alternate Function Open-Drain` | `Low/High` | Pull-ups integrados en PCB del display |
| **`PE7`** | **`TP_RST`** | `GPIO_Output` | Push-Pull, inicial `Low` | `Low` | Reset hardware del FT6336U (`300 ms` boot) |
| **`PB10`** | — | `I2C2_SCL` (`AF4`) | `Alternate Function Open-Drain` | `Low` | Bus dedicado **Sensor `OPT4048` (`0x44`) @ 100 kHz** |
| **`PB11`** | — | `I2C2_SDA` (`AF4`) | `Alternate Function Open-Drain` | `Low` | Aislado del sondeo táctil (`Timing = 0x307075B1`) |
| *(Opcional)* | `TP_INT` | `GPIO_Input` / `EXTI` | Input con Pull-Up | `Low` | No obligatorio en modo *polling* |

> [!IMPORTANT]
> **Por qué `PB8`/`PB9` para `I2C1`:** libera completamente **`PB6`** para `QUADSPI_BK1_NCS` (conectado físicamente a la W25Q64 en la FK750M1-VBT6) y además mantiene exactamente los mismos pines `I2C1` (`PB8`/`PB9`) que usabas en tu NUCLEO-F303RE.

### 2.4. Sistema, Oscilador, Depuración y Consola Serial

| Pin MCU | Función / Periférico | Modo CubeMX | Notas |
| :---: | :--- | :--- | :--- |
| **`PH0`** / **`PH1`** | `RCC_OSC_IN` / `RCC_OSC_OUT` | `HSE Crystal/Ceramic Resonator` | Cristal externo de **`25 MHz`** integrado en la FK750M1-VBT6 |
| **`PA13`** / **`PA14`** | `SWDIO` / `SWCLK` | `SYS → Debug: Serial Wire` | Depuración y programación ST-LINK |
| **`PA9`** / **`PA10`** *(recomendado)* | `USART1_TX` / `USART1_RX` (`AF7`) | `Asynchronous` @ `115200 8N1` | Consola UART para diagnóstico (JEDEC ID, telemetría OPT4048) |

---

## 3. Configuración Paso a Paso de Periféricos en STM32CubeMX

### 3.1. `QUADSPI` (Winbond `W25Q64JV` — 8 MB)
1. **`Connectivity → QUADSPI → Mode`:** `Bank1 with Quad SPI Lines`.
2. **Reasignación de pines:** haz clic izquierdo sobre `PB6` en el chip y selecciona `QUADSPI_BK1_NCS` (después de haber movido `I2C1` a `PB8`/`PB9`). Verifica que aparezcan exactamente `PB2`, `PB6`, `PD11`, `PD12`, `PE2`, `PD13`.
3. **`Parameter Settings`:**
   - `Clock Prescaler`: **`3`** ($240\text{ MHz} / (3 + 1) = \mathbf{60\text{ MHz}}$; estable para arrancar y validar).
   - `Fifo Threshold`: **`4`**.
   - `Sample Shifting`: **`Half Cycle`** (`QSPI_SAMPLE_SHIFTING_HALFCYCLE`).
   - `Flash Size`: **`22`** ($2^{22+1} = 2^{23} = 8{,}388{,}608\text{ B} = \mathbf{8\text{ MB}}$).
   - `Chip Select High Time`: **`4 Cycles`** ($4 \times 16.67\text{ ns} = 66.7\text{ ns} > 50\text{ ns}$ requeridos por W25Q64JV).
   - `Clock Mode`: **`Low`** (Mode 0).
   - `Flash ID`: **`Flash 1`** | `Dual Flash`: **`Disabled`**.
4. **`GPIO Settings`:** configurar **`Maximum output speed = Very High`** en los 6 pines (`PB2`, `PB6`, `PD11`, `PD12`, `PE2`, `PD13`).

#### ¿Qué hace exactamente cada parámetro de `QUADSPI`?

- **`ClockPrescaler = 3` (`60 MHz`):**  
  Divide el reloj kernel de QUADSPI (`D1HCLK = 240 MHz`) para generar la señal `QUADSPI_CLK` en `PB2` según la fórmula:
  $$f_{\text{QSPI\_CLK}} = \frac{f_{\text{D1HCLK}}}{\text{ClockPrescaler} + 1} = \frac{240\text{ MHz}}{3 + 1} = \mathbf{60\text{ MHz}}$$
  El `+1` existe porque el registro `QUADSPI_CR[31:24]` codifica el divisor como $N+1$ (`0` significa dividir entre 1). Aunque la **W25Q64JV** soporta hasta `104–133 MHz` en lectura Quad, empezar a `60 MHz` ofrece gran margen de integridad de señal (luego en PCB final se puede probar `Prescaler = 2` → `80 MHz` o `Prescaler = 1` → `120 MHz` si el chip es variante `-IQ/-IM` de 133 MHz).

- **`FifoThreshold = 4` (Umbral de FIFO interna de 32 bytes):**  
  El periférico QUADSPI incorpora una cola **FIFO de hardware de 32 bytes**. `FifoThreshold = 4` indica al controlador que active la bandera `FTF` (*FIFO Threshold Flag*, usada por `HAL_QSPI_Receive`/`Transmit` y por DMA) tan pronto como haya al menos **4 bytes disponibles** para leer (o 4 bytes libres para escribir). Fijarlo en `4` alinea perfectamente las transferencias a palabras nativas de **32 bits (4 bytes)** del Cortex-M7, reduciendo interrupciones y evitando pausas del reloj por *underrun* u *overrun*.

- **`SampleShifting = QSPI_SAMPLE_SHIFTING_HALFCYCLE` (Desplazamiento de muestreo de medio ciclo):**  
  En frecuencias altas (> 50 MHz), cuando el STM32 lanza un flanco de reloj en `PB2`, el dato devuelto por la W25Q64JV por `IO0..IO3` sufre tres retardos acumulados: propagación de salida del MCU + tiempo de acceso $t_{\text{CLQV}}$ de la Winbond (~6 ns) + retardo de pista y entrada GPIO. Si el MCU muestrea exactamente en el flanco de subida (`NONE`), puede leer justo en la zona inestable de transición. Activar **`Half Cycle`** retrasa el instante de muestreo **medio periodo de reloj** ($\approx 8.3\text{ ns}$ a 60 MHz), capturando cada bit justo en el centro estable de la ventana de datos.

- **`FlashSize = 22` (Capacidad total direccionable = 8 MB):**  
  Define cuántas líneas de dirección lógicas (en el registro `QUADSPI_DCR[20:16]`, campo `FSIZE`) tiene la Flash conectada mediante:
  $$\text{Tamaño} = 2^{\text{FSIZE} + 1}\text{ bytes}$$
  Para la **W25Q64JV** (64 Mbit = **8 MB** = $8{,}388{,}608 = 2^{23}$ bytes), el valor exacto es $\text{FSIZE} = 23 - 1 = \mathbf{22}$. Si este valor fuera menor (como el `1` por defecto = 4 bytes), cualquier acceso en modo *Memory-Mapped (XIP)* fuera de ese límite generaría fallo de bus; si fuera mayor, los accesos superiores se envolverían (*wrap-around*) sobre la misma memoria.

- **`ChipSelectHighTime = QSPI_CS_HIGH_TIME_4_CYCLE` (Tiempo mínimo de `/CS` en alto):**  
  Establece cuántos ciclos de `QUADSPI_CLK` debe permanecer desactivada la línea `/CS` (`PB6` en `HIGH`) entre el final de un comando y el inicio del siguiente. El datasheet de la **W25Q64JV** exige un tiempo mínimo de deselección $t_{\text{SHSL}} \ge 10\text{ ns}$ tras lectura y **$\ge 50\text{ ns}$** tras comandos de borrado/escritura. Con `4 Cycles` a `60 MHz` ($T = 16.67\text{ ns}$), `/CS` permanece en alto **$4 \times 16.67\text{ ns} = 66.7\text{ ns} > 50\text{ ns}$**, cumpliendo el datasheet con margen de seguridad en todo tipo de comandos.

- **`ClockMode = QSPI_CLOCK_MODE_0` (`Low`):**  
  Mantiene `QUADSPI_CLK` en estado bajo (`CPOL = 0`) cuando `/CS` está en alto (inactivo), que es el modo estándar soportado por la familia Winbond W25Qxx.

### 3.2. `SPI1` + `DMA1_Stream0` (Display `ST7796S`)
Tu configuración en [`spi.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/spi.c) quedó implementada así:
- **`Mode`:** `Full-Duplex Master` (`Hardware NSS = Disable`).
- **`Data Size`:** `8 Bits` | **`First Bit`:** `MSB First`.
- **`Prescaler`:** **`4`** (`PLL2P = 100 MHz` → **`25.0 Mbit/s`**; si en cables *jumper* largos notas ruido, baja temporalmente a `Prescaler = 8` → `12.5 MHz`).
- **`CPOL` / `CPHA`:** `Low` / `1 Edge` (SPI Mode 0).
- **Ajustes avanzados STM32H7:**
  - `NSSP Mode`: **`Disable`** (`SPI_NSS_PULSE_DISABLE`).
  - `Master Keep IO State`: **`Enable`** (`SPI_MASTER_KEEP_IO_STATE_ENABLE`).
- **`DMA Settings`:**
  - `SPI1_TX` → **`DMA1_Stream0`**, Direction `Memory To Peripheral`, Mode **`Normal`**, Data Width **`Byte / Byte`**, `MemInc = Enable`, `PeriphInc = Disable`, `Priority = Low` *(opcional subir a `High`)*.
- **`NVIC Settings`:** `DMA1 stream0 global interrupt` y `SPI1 global interrupt` habilitados.
- **`GPIO Settings`:** `PA5`, `PA6`, `PA7` en **`Very High`**.

#### ¿Qué son `NSSP Mode` y `Master Keep IO State` en el periférico SPI del STM32H7?

- **`NSSP Mode` (*NSS Pulse Management*, `SPI_NSS_PULSE_DISABLE`):**  
  Cuando está habilitado (`ENABLE`), el hardware SPI inserta automáticamente un **pulso en alto de 1 ciclo de reloj en la línea `NSS` entre cada palabra de datos transmitida** (útil solo para ciertos ADCs/DACs que exigen un pulso de sincronización por cada muestra usando `NSS` por hardware).  
  En nuestro colorímetro el Chip Select (`LCD_CS` en `PC4`) se controla **manualmente por software** (`SPI_NSS_SOFT`) y el controlador **ST7796S** espera flujos continuos de miles de píxeles sin pausas. Desactivarlo (`SPI_NSS_PULSE_DISABLE`) elimina retrasos entre bytes y permite transferencias DMA continuas *back-to-back* a `25 MHz` con máximo rendimiento de FPS.

- **`Master Keep IO State` (`SPI_MASTER_KEEP_IO_STATE_ENABLE`):**  
  Es una función del periférico SPI v2 de los STM32H7/H5 que controla qué ocurre con los pines `SCK` (`PA5`) y `MOSI` (`PA7`) en los instantes en que el periférico SPI se deshabilita (`SPE = 0`, algo que `HAL_SPI_Transmit()` y el callback de fin de `HAL_SPI_Transmit_DMA()` hacen al terminar cada transacción):
  - Con **`DISABLE`** (valor por defecto): al apagarse `SPE`, el periférico suelta `SCK` y `MOSI` a **alta impedancia (flotantes)**. Un ruido eléctrico o la capacitancia del cable puede inducir un flanco falso en `SCK` antes de que `LCD_CS` suba, haciendo que el ST7796S desplace 1 bit toda la imagen y muestre colores corruptos o pantalla en blanco.
  - Con **`ENABLE`**: los pines permanecen **conducidos activamente en su estado lógico inactivo** (`SCK = LOW` en Mode 0) incluso entre transacciones, eliminando *glitches* de reloj hacia el display.

### 3.3. `I2C1` (`OPT4048` + `FT6336U`)
- **`Mode`:** `I2C` (reasignado a **`PB8` SCL** y **`PB9` SDA**).
- **`Parameter Settings`:**
  - `I2C Speed Mode`: **`Standard Mode (100 kHz)`** para pruebas con cables largos hacia el cabezal 3D, o **`Fast Mode (400 kHz)`** en PCB final.
  - *(Nota: el `Timing = 0x20303A56` actual en tu `.ioc` con `D2PCLK1 = 120 MHz` genera ~`250 kHz`, válido para ambos chips si los pull-ups son de `4.7 kΩ` o `2.2 kΩ`.)*
  - `Analog Filter`: `Enabled` | `Digital Filter`: `0` | `Addressing Mode`: `7-bit`.

### 3.4. `Project Manager → Code Generator` (Recomendación de Organización)
- Activa **`Generate peripheral initialization as a pair of '.c/.h' files per peripheral`** (`CoupleFile = true`): separa `quadspi.c`, `spi.c`, `i2c.c`, `dma.c`, `gpio.c` y `usart.c` manteniendo `main.c` igual de limpio y modular que en tu proyecto `NUCLEO-F303_OPT4048_V2.0`.
- Sube `Minimum Stack Size` en `Project Manager → Linker Settings` de `0x400` (`1 KB`) a **`0x2000` (`8 KB`)** (con LVGL v9 + `OPT4048_GetColorData` + HAL H7, `1 KB` de stack provocaría *HardFault* por desbordamiento de pila al iniciar LVGL).

---

## 4. Próximo Paso de Validación en Banco

Una vez aplicados estos cambios en CubeMX y regenerado el código:
1. Verificar compilación limpia (`cmake --build build/Debug`).
2. Ejecutar una lectura de **JEDEC ID (`0x9F`)** sobre `hqspi` y confirmar por `USART1` la respuesta **`0xEF 0x40 0x17`** (Winbond `W25Q64JV-IQ`).
3. Ejecutar el test de colores sólidos en el **ST7796S** sobre `SPI1 + DMA1_Stream0` antes de portar LVGL y la arquitectura XIP.

> Ver también: [`02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Docs/02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md) para el análisis completo de `PLL1`, `PLL2`, latencia de Flash, MPU y caché del Cortex-M7.
