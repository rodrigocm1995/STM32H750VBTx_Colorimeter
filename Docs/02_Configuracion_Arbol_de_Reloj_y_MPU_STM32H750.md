# Guía de Configuración del Árbol de Reloj, MPU y Caché — `STM32H750VBT6`

**Proyecto:** `STM32H750VBTx_Colorimeter`  
**MCU:** STMicroelectronics **STM32H750VBT6** (ARM Cortex-M7 Rev V @ **480 MHz**, `HSE = 25 MHz`)  
**Fuentes Auditadas:** [`Core/Src/main.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/main.c#L127-L179), [`Core/Src/stm32h7xx_hal_msp.c`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/stm32h7xx_hal_msp.c) y [`STM32H750VBTx_Colorimeter.ioc`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/STM32H750VBTx_Colorimeter.ioc#L176-L264)

---

## 1. Arquitectura General del Árbol de Reloj (Verificada en `main.c`)

Tu configuración de reloj en CubeMX lleva el **STM32H750VBT6** a su frecuencia máxima nominal de **`480 MHz`** partiendo del cristal externo de **`25 MHz`** montado en la placa **FANKE FK750M1-VBT6 V1.1** (`PH0` / `PH1`):

```text
                        ┌───────────────────────────────────────────────────────────────────┐
                        │  PLL1 (Reloj Principal del Sistema)                               │
                        │  VCO1_in  = 25 MHz / M(5)  = 5.0 MHz   [Rango VCI: 4–8 MHz]       │
                        │  VCO1_out = 5.0 MHz × N(192) = 960 MHz [VCOWIDE: 192–960 MHz]     │
                        │  PLL1P    = 960 MHz / P(2) = 480 MHz  ──► SYSCLK / CPU (480 MHz)  │
                        │                                           │                       │
  ┌──────────────┐      │                                           ▼ D1CPRE (/1)           │
  │  HSE Crystal ├──────┤                                      Cortex-M7 = 480 MHz          │
  │    25 MHz    │      │                                           │                       │
  │  (PH0 / PH1) │      │                                           ▼ HPRE (/2)             │
  └──────┬───────┘      │                                    AXI / HCLK3 / AHB1-4 = 240 MHz │
         │              │                                           ├──► QUADSPI_CLK = 240 MHz
         │              │                                           └──► APB1/2/3/4 (/2) = 120 MHz
         │              │                                                ├──► I2C1 (D2PCLK1 = 120 MHz)
         │              │                                                ├──► USART1 (120 MHz)
         │              │                                                └──► Timers (×2 = 240 MHz)
         │              └───────────────────────────────────────────────────────────────────┘
         │
         │              ┌───────────────────────────────────────────────────────────────────┐
         └─────────────►│  PLL2 (Reloj Dedicado para SPI1 — Display ST7796S)                │
                        │  VCO2_in  = 25 MHz / M(2)  = 12.5 MHz  [Rango VCI: 8–16 MHz]      │
                        │  VCO2_out = 12.5 MHz × N(16) = 200 MHz [VCOWIDE: 192–836 MHz]     │
                        │  PLL2P    = 200 MHz / P(2) = 100 MHz  ──► SPI123 Kernel = 100 MHz │
                        │                                           └──► SPI1 (/4) = 25 MHz │
                        └───────────────────────────────────────────────────────────────────┘
```

---

## 2. Desglose Técnico de Cada Etapa en `SystemClock_Config()`

### 2.1. Regulador Interno de Voltaje (`LDO + VOS0`) y Latencia de Flash
En el **STM32H750** (revisión de silicio **Rev V**), operar a `480 MHz` exige habilitar el nivel de sobre-escalado **VOS0** (`1.35 V` internos en el núcleo):
1. `HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY)` (`main.c:134`): selecciona el regulador LDO interno (el `STM32H750VBT6` en LQFP-100 no tiene SMPS interno, por lo que **siempre debe ser `PWR_LDO_SUPPLY`**; si se eligiera SMPS el chip quedaría bloqueado hasta hacer *boot* por `BOOT0`).
2. `__HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0)` (`main.c:138`): habilita **VOS0** (necesario por encima de `400 MHz`) y espera `PWR_FLAG_VOSRDY`.
3. `FLASH_LATENCY_4` (`main.c:175`): con `AXI/HCLK3 = 240 MHz` bajo `VOS0`, el datasheet exige exactamente **4 estados de espera (`4 WS`)** para lecturas confiables de la Flash interna.

### 2.2. Tabla de Frecuencias Verificadas de Todos los Dominios

| Dominio / Periférico | Fuente / Divisor | Frecuencia Real | Límite Máx. STM32H750 (`VOS0`) | Estado |
| :--- | :--- | :---: | :---: | :---: |
| **Cristal Externo (`HSE`)** | Oscilador `PH0`/`PH1` | **`25.0 MHz`** | `4–48 MHz` | OK |
| **CPU Cortex-M7 (`SYSCLK`)** | `PLL1P` (`DIV1`) | **`480.0 MHz`** | `480 MHz` | OK (máximo nominal) |
| **Bus AXI / AHB1,2,3,4 (`HCLK`)** | `SYSCLK / 2` (`RCC_HCLK_DIV2`) | **`240.0 MHz`** | `240 MHz` | OK (máximo nominal) |
| **APB1 / APB2 / APB3 / APB4** | `HCLK / 2` (`DIV2`) | **`120.0 MHz`** | `120 MHz` | OK (máximo nominal) |
| **Timers (APB1 y APB2)** | `2 × PCLK` | **`240.0 MHz`** | `240 MHz` | OK |
| **Kernel `QUADSPI`** | `D1HCLK` (`HCLK3`) | **`240.0 MHz`** | `240 MHz` | OK *(usar `Prescaler=3` → **60 MHz** en bus W25Q64)* |
| **Kernel `SPI1` (`SPI123`)** | `PLL2P` (`M=2, N=16, P=2`) | **`100.0 MHz`** | `200 MHz` | OK *(con `SPI1 Prescaler=/4` → **25.0 MHz**)* |
| **Kernel `I2C1` (`I2C123`)** | `D2PCLK1` (`APB1`) | **`120.0 MHz`** | `125 MHz` | OK (`Timing = 0x20303A56` ≈ `250 kHz`) |
| **Kernel `USART1`** *(al activarlo)* | `D2PCLK2` (`APB2`) | **`120.0 MHz`** | `120 MHz` | OK (`115200 bps` con error `< 0.01 %`) |

> [!TIP]
> **¿Por qué es un acierto usar `PLL2P = 100 MHz` para `SPI1`?**  
> Permite obtener frecuencias redondas y óptimas para el controlador **ST7796S** cambiando un solo divisor en `SPI1`:
> - `Prescaler = /2` → **`50.0 MHz`** (máximo práctico en PCB corta)
> - `Prescaler = /4` → **`25.0 MHz`** (ideal en pruebas y PCB; actual en tu `.ioc`)
> - `Prescaler = /8` → **`12.5 MHz`** (respaldo ultra-seguro en cables *jumper* largos)

---

## 3. Configuración de la MPU (*Memory Protection Unit*) y Caché L1 en Cortex-M7

A diferencia del Cortex-M4 (`STM32F303RE`), el **Cortex-M7** integra **16 KB de `I-Cache`**, **16 KB de `D-Cache`** y un motor de **ejecución especulativa**. Esto exige configurar correctamente la **MPU** para evitar dos fallos clásicos del STM32H7.

### 3.1. Región 0 (Generada por CubeMX — Protección Anti-Lecturas Especulativas)
En [`main.c:389-414`](file:///D:/STM32_Projects/STM32H750VBTx_Colorimeter/Core/Src/main.c#L389-L414), al aceptar la recomendación inicial de CubeMX, se creó automáticamente la región base según la nota de aplicación **ST AN4838**:

| Parámetro MPU | Valor en `main.c` | Qué hace exactamente |
| :--- | :---: | :--- |
| `Number` | `MPU_REGION_NUMBER0` | Región de respaldo de menor prioridad (las regiones 1, 2, ... la sobrescriben). |
| `BaseAddress` / `Size` | `0x00000000` / **`4 GB`** | Cubre todo el espacio de direcciones de 32 bits. |
| `SubRegionDisable` | **`0x87`** (`1000 0111`₂) | Excluye las subregiones 0, 1, 2 (Flash interna `0x08000000`, SRAM `0x20000000`–`0x38000000`, periféricos `0x40000000`–`0x5FFFFFFF`) y la subregión 7 (registros del núcleo `0xE0000000`). **Bloquea** las regiones externas `0x60000000`–`0xDFFFFFFF` (FMC y **QUADSPI `0x90000000`**). |
| `AccessPermission` | `MPU_REGION_NO_ACCESS` | Impide que el núcleo realice lecturas especulativas en memoria externa no inicializada (evita cuelgues del bus QSPI). |
| `TEX / C / B` | `TEX=0, C=0, B=0` | Atributo *Strongly-Ordered* (sin reordenamiento ni caché). |

### 3.2. Regiones Adicionales Necesarias para el Colorímetro 2.0

Cuando habilites **QSPI Memory-Mapped (XIP)** y **`I-Cache` / `D-Cache`** + **DMA en `SPI1`**, deberás agregar **2 regiones MPU** en `MPU_Config()` (puedes hacerlo directamente en CubeMX en `System Core → CORTEX_M7`):

| Región | Dirección Base | Tamaño | Atributos (`TEX / C / B`) | Acceso / Exec | Propósito en el Colorímetro 2.0 |
| :---: | :---: | :---: | :--- | :--- | :--- |
| **Región 1** *(QSPI W25Q64)* | **`0x90000000`** | **`8 MB`** | `TEX=0, C=1, B=1` (*Write-Back, Cacheable*) | `FULL_ACCESS`, `EXEC_ENABLE` | Habilita lectura ultrarrápida con caché L1 y ejecución XIP de assets LVGL, tabla `pantone_lut` y código en la Winbond `W25Q64JV` sin exceder sus 8 MB físicos. |
| **Región 2** *(Buffers DMA LVGL)* | **`0x30000000`** *(SRAM D2)* | **`32 KB`** *(o `64 KB`)* | `TEX=1, C=0, B=0` (*Normal, Non-Cacheable*) | `FULL_ACCESS`, `EXEC_DISABLE` | Aloja los *draw buffers* de LVGL que envía **`DMA1_Stream0` hacia `SPI1`**. Al ser no cacheable, garantiza coherencia total entre CPU y DMA sin rayas ni píxeles corruptos cuando `D-Cache` está activada. |

> [!WARNING]
> **Regla de oro de DMA en STM32H750 (`DTCM` vs `RAM_D1` / `RAM_D2`):**  
> En el STM32H750, **`DMA1` y `DMA2` NO tienen acceso físico a la memoria `DTCMRAM` (`0x20000000`, 128 KB)** — si el linker coloca el buffer de LVGL en `DTCMRAM`, `HAL_SPI_Transmit_DMA()` transferirá ceros o fallará con error de transferencia (`TEIF`). Los buffers de DMA deben colocarse explícitamente en **`RAM_D1` (`0x24000000`, 512 KB AXI SRAM)** o **`RAM_D2` (`0x30000000`, 288 KB)** usando un atributo de sección (ej. `__attribute__((section(".dma_buffer")))`).

---

## 4. Lista de Verificación Rápida antes de Compilar y Probar

- [ ] `PWR_LDO_SUPPLY` y `PWR_REGULATOR_VOLTAGE_SCALE0` confirmados en `SystemClock_Config()`.
- [ ] `HSE` verificado en **`25 MHz`** → `SYSCLK = 480 MHz`, `HCLK = 240 MHz`, `PCLK1..4 = 120 MHz`.
- [ ] `SPI1` alimentado por `PLL2P = 100 MHz` → `25 MHz` (`Prescaler = /4`) con pines `PA5/PA6/PA7` en velocidad `Very High`.
- [ ] `QUADSPI` alimentado por `D1HCLK = 240 MHz` → `60 MHz` (`Prescaler = 3`), `FlashSize = 22` (`8 MB`), pines en `PB2/PB6/PD11/PD12/PE2/PD13` en velocidad `Very High`.
- [ ] `I2C1` movido a `PB8`/`PB9` (liberando `PB6` para `QUADSPI_BK1_NCS`).
- [ ] Buffers de `SPI1_TX` DMA ubicados en `RAM_D1` (`0x24000000`) o `RAM_D2` (`0x30000000`), nunca en `DTCMRAM` (`0x20000000`).
