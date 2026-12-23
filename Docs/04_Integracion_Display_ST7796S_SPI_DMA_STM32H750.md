# 04. Integración del Display TFT ST7796S por SPI1 + DMA1_Stream0 y MPU Región 2 (`RAM_D2`)

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Placa base:** FANKE `FK750M1-VBT6 V1.1` (`STM32H750VBT6` @ 480 MHz)  
**Display:** Waveshare 3.5" IPS TFT `ST7796S` (`320×480` nativo, operando en `Landscape 480×320`)  
**Rama de desarrollo:** `feature/st7796s-spi-dma-driver`  
**Prerrequisitos documentales:**
- [01_Asignacion_y_Configuracion_de_Pines_STM32H750.md](./01_Asignacion_y_Configuracion_de_Pines_STM32H750.md)
- [02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md](./02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md)
- [03_Arquitectura_y_Driver_QSPI_W25Q64_STM32H750.md](./03_Arquitectura_y_Driver_QSPI_W25Q64_STM32H750.md)

---

## 1. Arquitectura Modular del Subsistema HMI

Siguiendo la misma estructura por capas de `NUCLEO-F303_OPT4048_V2.0`, el subsistema de pantalla queda organizado con separación estricta entre configuración física de placa, coordinación de alto nivel y driver de silicio:

```text
STM32H750VBTx_Colorimeter/
├── Core/
│   ├── Board_Config/
│   │   ├── board_config.h          # Macro BOARD_DMA_BUFFER, g_boardLcdConfig, g_boardHmiConfig
│   │   └── board_config.c          # Descriptores .rodata + Board_InitDmaMemory() (RAM_D2 + MPU R2)
│   ├── HMI/
│   │   ├── Display/
│   │   │   ├── ST7796S.h           # Comandos, paleta RGB565, API síncrona y DMA agnóstica del MCU
│   │   │   └── ST7796S.c           # Driver ST7796S (con soporte SPI1 DMA y guarda HAL_TIM)
│   │   └── HMI_Manager/
│   │       ├── HMI_Manager.h       # Coordinador de alto nivel del subsistema HMI
│   │       └── HMI_Manager.c       # Buffer s_hmiDmaBuffer en RAM_D2 + Self-Test DMA cronometrado
│   └── Src/
│       └── main.c                  # Board_InitDmaMemory(), HMI_Manager_Init/SelfTest y callbacks SPI
├── STM32H750xx_FLASH.ld            # Nueva sección .dma_buffer (NOLOAD) mapeada en RAM_D2
└── Docs/
    └── 04_Integracion_Display_ST7796S_SPI_DMA_STM32H750.md
```

### Diagrama de flujo de datos e interrupciones (`SPI1 + DMA1_Stream0`)

```mermaid
flowchart LR
    CPU["Cortex-M7 CPU<br/>HMI_Manager.c"]
    RAMD2["RAM_D2 (0x30000000)<br/>s_hmiDmaBuffer (19,200 B)<br/>MPU Región 2: Non-Cacheable"]
    DMA["DMA1_Stream0<br/>(Dominio D2 nativo)"]
    SPI["SPI1 @ 25 MHz<br/>(PA5/PA6/PA7, NSSP=OFF)"]
    TFT["ST7796S IPS 3.5&quot;<br/>480×320 RGB565"]
    ISR["DMA1_Stream0_IRQHandler<br/>→ SPI1_IRQHandler (EOT)<br/>→ HAL_SPI_TxCpltCallback"]

    CPU -->|"escribe franja 480×20"| RAMD2
    RAMD2 -->|"lectura directa D2"| DMA
    DMA -->|"SPI1_TX FIFO"| SPI
    SPI -->|"MOSI + SCK (CS=PC4, DC=PC5)"| TFT
    SPI -.->|"bandera EOT"| ISR
    ISR -.->|"CS=HIGH, dmaTxCount++, isDmaBusy=false"| CPU
```

---

## 2. Tabla de Conexiones Físicas (`FANKE FK750M1-VBT6 V1.1` ↔ `ST7796S`)

| Señal del Display | Pin MCU | Periférico / Modo | Configuración eléctrica |
| :--- | :---: | :--- | :--- |
| **`SCK` (SCL)** | `PA5` | `SPI1_SCK` (AF5) | `VERY_HIGH`, `25 MHz` (`PLL2P 100 MHz / 4`) |
| **`MISO` (SDO)** | `PA6` | `SPI1_MISO` (AF5) | `VERY_HIGH` (opcional para lectura) |
| **`MOSI` (SDA)** | `PA7` | `SPI1_MOSI` (AF5) | `VERY_HIGH`, `MasterKeepIOState = ENABLE` |
| **`CS` (Chip Select)** | `PC4` | `GPIO_Output` (`LCD_CS`) | Push-Pull, activo en **LOW** (gestionado por software) |
| **`DC` (Data/Cmd)** | `PC5` | `GPIO_Output` (`LCD_DC`) | Push-Pull (`LOW` = Comando, `HIGH` = Datos) |
| **`RST` (Reset)** | `PB0` | `GPIO_Output` (`LCD_RST`) | Push-Pull, pulso de reset 100 ms LOW + 120 ms HIGH |
| **`BL` (Backlight)** | `PB1` | `GPIO_Output` (`LCD_BL`) | Push-Pull digital (`HIGH` = 100%, `LOW` = OFF) |
| **`VCC` / `GND`** | `3.3V` / `GND` | Alimentación | Lógica 3.3 V |

> **Nota sobre Backlight (`PB1`):** Actualmente `HAL_TIM_MODULE_ENABLED` está deshabilitado en `stm32h7xx_hal_conf.h`, por lo que `PB1` opera como control digital On/Off. En `ST7796S.h/.c`, los campos `pHTimBl` y `channelBl` están protegidos mediante `#ifdef HAL_TIM_MODULE_ENABLED`, permitiendo migrar `PB1` a `TIM3_CH4` PWM en el futuro sin romper compatibilidad.

---

## 3. Regla Crítica del STM32H750: ¿Por qué `DTCMRAM` falla con `DMA1`?

En el script de enlazador por defecto de CubeMX (`STM32H750xx_FLASH.ld`), todas las variables globales y estáticas (`.data` y `.bss`) se ubican en **`DTCMRAM` (`0x20000000`, 128 KB)**.

Sin embargo, en la matriz de buses del **STM32H750**:
- `DTCMRAM` es una memoria estrechamente acoplada al núcleo Cortex-M7: **únicamente el CPU y el MDMA tienen acceso a ella**.
- Los controladores **`DMA1` y `DMA2` viven en el Dominio D2** y **no tienen ruta física hacia `DTCMRAM`**. Si se pasa un puntero en `0x2000xxxx` a `HAL_SPI_Transmit_DMA()`, el canal DMA falla inmediatamente con **Transfer Error (`DMA_TEIF`)** y el display no recibe datos.

### Solución implementada en 3 pasos

#### Paso 1 — Sección `.dma_buffer (NOLOAD)` en `STM32H750xx_FLASH.ld`
Se agregó una sección explícita al final de `SECTIONS` ubicada en **`RAM_D2` (`0x30000000`, 288 KB)**:

```ld
/* Non-cacheable DMA buffers in Domain D2 SRAM (native to DMA1/DMA2, inaccessible in DTCMRAM) */
.dma_buffer (NOLOAD) : ALIGN(32)
{
  _sdma_buffer = .;
  *(.dma_buffer)
  *(.dma_buffer*)
  . = ALIGN(32);
  _edma_buffer = .;
} >RAM_D2
```

- **¿Por qué `(NOLOAD)`?** En el arranque (`startup_stm32h7xx.s`), antes de llegar a `main()`, los relojes de `SRAM1/2/3` en el Dominio D2 aún se encuentran apagados (ya que `DATA_IN_D2_SRAM` está deshabilitado por defecto en `system_stm32h7xx.c`). Al marcar `.dma_buffer` como `(NOLOAD)`, el código de inicio no intenta escribir en `0x30000000` prematuramente.
- **¿Por qué `ALIGN(32)`?** Alinea todos los buffers a las líneas de caché de 32 bytes del Cortex-M7.

#### Paso 2 — Activación de relojes D2 SRAM y MPU Región 2 (`Board_InitDmaMemory()`)
En [board_config.c](../Core/Board_Config/board_config.c), antes de inicializar los gestores, `main.c` invoca `Board_InitDmaMemory()`:

1. Habilita los relojes de las tres bancadas SRAM del Dominio D2 (`RCC->AHB2ENR`):
   ```c
   __HAL_RCC_D2SRAM1_CLK_ENABLE();
   __HAL_RCC_D2SRAM2_CLK_ENABLE();
   __HAL_RCC_D2SRAM3_CLK_ENABLE();
   ```
2. Configura la **MPU Región 2** sobre `0x30000000` (`256 KB`: `SRAM1` 128 KB + `SRAM2` 128 KB) como memoria **Normal Non-Cacheable** (`TEX = 1`, `C = 0`, `B = 0`, `S = 0`, `XN = 1`), siguiendo las notas de aplicación **ST AN4838 / AN4839**:
   - Garantiza coherencia total de datos entre CPU y `DMA1_Stream0` incluso cuando se habilite la `D-Cache` del Cortex-M7, sin necesidad de llamar manualmente a `SCB_CleanDCache_by_Addr()` antes de cada transferencia SPI.
   - Mantiene libre toda la **`RAM` AXI (`0x24000000`, 512 KB)** como memoria cacheable de alta velocidad para futuros widgets y heap de LVGL.

#### Paso 3 — Macro portable `BOARD_DMA_BUFFER` en `board_config.h`
Cualquier módulo de alto nivel declara buffers aptos para DMA de forma declarativa:

```c
#define BOARD_DMA_BUFFER __attribute__((section(".dma_buffer"), aligned(32)))

/* En HMI_Manager.c: 20 filas completas en Landscape (480 x 20 x 2 = 19,200 B) */
static uint8_t s_hmiDmaBuffer[HMI_DMA_BUF_BYTES] BOARD_DMA_BUFFER;
```

### Mapa completo de regiones MPU activas en el STM32H750

| Región MPU | Dirección Base | Tamaño | Atributos | Propietario / Propósito |
| :---: | :---: | :---: | :--- | :--- |
| **Región 0** | `0x00000000` | `4 GB` (`SRD=0x87`) | `NO_ACCESS`, `XN` | `main.c` (`MPU_Config`) — Bloqueo *background* de lecturas especulativas en FMC/QSPI |
| **Región 1** | `0x90000000` | `8 MB` | `FULL_ACCESS`, `TEX=0`, `C=1`, `B=1` | `Storage_Manager` — Ventana dinámica QSPI XIP (abierta solo en Memory-Mapped) |
| **Región 2** | `0x30000000` | `256 KB` | `FULL_ACCESS`, `TEX=1`, `C=0`, `B=0`, `XN` | `Board_Config` (`Board_InitDmaMemory`) — Pool DMA Non-Cacheable en `RAM_D2` |

---

## 4. Particularidades Técnicas de `SPI1 + DMA1` en STM32H7

1. **Cadena obligatoria de interrupciones (`DMA1_Stream0` → `SPI1 EOT`):**
   - A diferencia del STM32F3 (donde `DMA_TC` dispara directamente `HAL_SPI_TxCpltCallback`), en el periférico SPIv2 del **STM32H7** la finalización del DMA solo significa que el último byte entró a la TX FIFO del SPI.
   - La HAL habilita entonces la interrupción **`SPI_IT_EOT` (End Of Transfer)** en `SPI1_IRQn`. Solo cuando el último bit abandona físicamente el registro de desplazamiento hacia `PA7`, `SPI1_IRQHandler` invoca `HAL_SPI_TxCpltCallback()`, garantizando que levantar `LCD_CS (PC4 = HIGH)` nunca corte los últimos píxeles en vuelo.
   - En `main.c` (`USER CODE BEGIN 4`), tanto `HAL_SPI_TxCpltCallback()` como `HAL_SPI_ErrorCallback()` se enrutan hacia `HMI_Manager`.

2. **Límite de 16 bits por transferencia (`65,534 B`):**
   - En STM32H7, tanto `SPI1->CR2.TSIZE` como `DMA1_Stream0->NDTR` son contadores de **16 bits** (`máximo 65,535 bytes`).
   - `ST7796S_WriteBufferDMA()` valida explícitamente `byteSize <= ST7796S_DMA_MAX_TRANSFER_BYTES (65534U)` para evitar truncamientos silenciosos al castear a `uint16_t`.

3. **Renderizado por franjas horizontales (`ST7796S_FillRectDMA`) — Patrón idéntico a LVGL:**
   - El driver `ST7796S` permanece 100% agnóstico del MCU: **no** reserva buffers DMA propios, sino que recibe el puntero `pDmaBuf` y su tamaño `dmaBufBytes` por inyección de dependencias desde `HMI_Manager`.
   - Para llenar una pantalla completa `480×320` (`307,200 B`) usando `s_hmiDmaBuffer` (`19,200 B` = 20 filas):
     - Divide el rectángulo en **16 franjas horizontales** (`y = 0..19`, `20..39`, …, `300..319`).
     - En cada franja ejecuta `ST7796S_SetAddressWindow()` → `ST7796S_WriteBufferDMA()` → espera atómica con timeout `ST7796S_WaitDmaComplete()` (500 ms) verificando `hasDmaError`.
   - Este es **exactamente el mismo ciclo de llamadas (`SetAddressWindow` + `WriteBufferDMA` + `TxCpltCallback`)** que usará `lvgl_port.c` (`disp_flush`) en la siguiente etapa.

4. **Velocidad teórica esperada a 25 MHz:**
   - A `25 MHz` en modo 8-bit continuo: $\text{tasa bruta} = \frac{25\text{ MHz}}{8\text{ bits/B}} = 3.125\text{ MB/s}$.
   - Un cuadro completo `480×320×2 B = 307,200 B` debería tardar aproximadamente **~99–105 ms** (~`2.9–3.1 MB/s` efectivos incluyendo los 16 encabezados `CASET`/`RASET`/`RAMWR`).

---

## 5. Bitácora de Compilación y Verificación en Hardware

### 5.1 Compilación (`Debug`, CMake + Ninja)

- **Resultado:** `0 errores`, `0 warnings` en todos los archivos del proyecto.

| Región de Memoria | Utilizado | Capacidad Total | Porcentaje | Observación |
| :--- | :---: | :---: | :---: | :--- |
| **`FLASH` (Interna H750)** | `71,060 B` | `128 KB` | `54.21 %` | Incluye HAL + QSPI + StorageManager + ST7796S + HMI_Manager |
| **`DTCMRAM`** | `11,312 B` | `128 KB` | `8.63 %` | Pila (`8 KB`), handles y variables de control |
| **`RAM` (AXI D1)** | `0 B` | `512 KB` | `0.00 %` | 100% libre para heap y objetos LVGL |
| **`RAM_D2` (`.dma_buffer`)** | `19,200 B` | `288 KB` | `6.51 %` | `s_hmiDmaBuffer` @ `0x30000000` (MPU Región 2 Non-Cacheable) |
| **`RAM_D3`** | `0 B` | `64 KB` | `0.00 %` | Libre |

### 5.2 Prueba en silicio (`HMI_Manager_RunSelfTest` — Verificado en hardware)

Salida real capturada por consola serial (`USART1` a `115200 8N1`) sobre la placa **FANKE FK750M1-VBT6 V1.1** con el panel **Waveshare 3.5" IPS ST7796S**:

```text
==================================================
    STM32H750 Colorimeter 2.0 Hub Started         
==================================================

[STORAGE] Inicializando Winbond W25Q64JV sobre QUADSPI...
[STORAGE] OK | JEDEC: 0xEF4017 | UID: 00000000-DF62A018 | QE=1
[HMI] Inicializando TFT ST7796S (SPI1 @ 25 MHz + DMA1_Stream0)...
[HMI] OK | Resolucion: 480x320 | IPS=1 | Orden=BGR | DMA Buf @ 0x30000000 (19200 B)

--- HMI_Manager Self-Test (ST7796S SPI1 + DMA1_Stream0) ---
[OK]    DMA Fill ROJO  (0xF800) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill VERDE (0x07E0) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill AZUL  (0x001F) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill BLANCO(0xFFFF) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill NEGRO (0x0000) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    Patron visual DMA completado | Total IRQs DMA1/SPI1: 96
-----------------------------------------------------------
```

**Análisis de rendimiento medido en hardware:**
- **Eficiencia del bus SPI1 (`99.2 %`):** El techo físico absoluto a `25 MHz` en 8-bit es `3.125 MB/s` (`98.3 ms` por `307,200 B`). Los **`99 ms` (`3.10 MB/s`)** medidos en silicio confirman latencia prácticamente nula entre las 16 franjas DMA.
- **Integridad de la cadena de interrupciones (`96 IRQs` exactas, `0` errores):** `5 cuadros × 16 franjas = 80 IRQs` + `16 franjas` del patrón geométrico = `96` interrupciones `DMA1_Stream0 → SPI1 EOT → HAL_SPI_TxCpltCallback` completadas limpiamente.
- **Ubicación verificada en `RAM_D2` (`0x30000000`):** `s_hmiDmaBuffer (19,200 B)` operó dentro de la **MPU Región 2** (*Non-Cacheable*) sin ningún error `DMA_TEIF` ni conflicto con la Flash externa `W25Q64JV` (`0xEF4017`).
