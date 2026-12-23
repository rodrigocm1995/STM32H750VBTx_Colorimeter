# 05. Integración del Panel Táctil Capacitivo FT6336U sobre `I2C1`

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Placa base:** FANKE `FK750M1-VBT6 V1.1` (`STM32H750VBT6` @ 480 MHz)  
**Controlador táctil:** FocalTech `FT6336U` (panel Waveshare 3.5" IPS, dirección 7-bit `0x38`)  
**Rama de desarrollo:** `feature/ft6336u-i2c-touch-driver`  
**Prerrequisitos documentales:**
- [01_Asignacion_y_Configuracion_de_Pines_STM32H750.md](./01_Asignacion_y_Configuracion_de_Pines_STM32H750.md)
- [04_Integracion_Display_ST7796S_SPI_DMA_STM32H750.md](./04_Integracion_Display_ST7796S_SPI_DMA_STM32H750.md)

---

## 1. Arquitectura Modular y Bus Compartido `I2C1`

El controlador táctil **FT6336U** se integra dentro de la capa HMI reutilizando la abstracción universal **`i2c_bus`** (`D:/STM32_Projects/Common/I2C/`), enlazada automáticamente por `stm32_helper.cmake`. Esto garantiza direccionamiento canónico de **7 bits** (`0x38`) y recuperación automática ante bloqueos (*anti-lockup*) en un bus `I2C1` que posteriormente se compartirá con el sensor de color **OPT4048** (`0x44`).

```text
Core/
├── Board_Config/
│   ├── board_config.h              # extern const FT6336U_InitTypeDef g_boardTouchConfig
│   └── board_config.c              # Inyección de &hi2c1, 0x38 y TP_RST (PE7) en .rodata
├── HMI/
│   ├── Display/
│   │   ├── ST7796S.h / .c          # Driver TFT ST7796S (SPI1 + DMA1_Stream0)
│   │   └── ...
│   ├── Touch/
│   │   ├── FT6336U.h               # Mapa de registros, máscaras, enums y prototipos ST
│   │   └── FT6336U.c               # Driver FT6336U sobre i2c_bus (burst 6 B @ 0x02)
│   └── HMI_Manager/
│       ├── HMI_Manager.h           # API unificada Display + Touch (GetTouch, DrawTouchMarker)
│       └── HMI_Manager.c           # Escaneo I2C1, init coordinado, transformación de ejes
└── Src/
    └── main.c                      # Bucle de sondeo 50 Hz (20 ms) con trazo visual cian
```

---

## 2. Conexiones Físicas del Táctil (`Display Waveshare` ↔ `FK750M1-VBT6 V1.1`)

Además de los 8 cables del display ya conectados en la etapa anterior, solo se agregan **3 cables** hacia los headers laterales de la tarjeta `FK750M1-VBT6 V1.1`:

| Pin Display | Etiqueta Display | Pin MCU (`FK750M1-VBT6`) | Periférico / Configuración | Nota |
| :---: | :--- | :---: | :--- | :--- |
| **12** | **`TP_SDA`** | **`PB9`** | `I2C1_SDA` (AF4, Open-Drain, 400 kHz) | Pull-up incluido en PCB del display |
| **13** | **`TP_SCL`** | **`PB8`** | `I2C1_SCL` (AF4, Open-Drain, 400 kHz) | `D2PCLK1 = 120 MHz`, `Timing = 0x20303A56` |
| **14 / 15** | **`TP_RST`** | **`PE7`** | `GPIO_Output` (Push-Pull) | Pulso LOW 20 ms → HIGH **300 ms** (tiempo de boot interno del FT6336U) |
| *(Opcional)* | **`TP_INT`** | *Libre (N/C)* | Modo Polling (`intPort = NULL`) | `FT6336U_INT_POLLING` en registro `0xA4` |

> **Nota sobre `I2C1` y `PB6`:** En la etapa 01 se movió `I2C1` a `PB8`/`PB9` para evitar colisión con `QUADSPI_BK1_NCS` (`PB6`). Ambos periféricos (`QUADSPI` y `I2C1`) coexisten sin interferencias.

---

## 3. Flujo de Inicialización y Transformación de Coordenadas

### 3.1 Secuencia en `HMI_Manager_Init()`
1. Inicializa el display `ST7796S`.
2. Ejecuta un pulso de reset hardware en `PE7` (`LOW 20 ms` → `HIGH 300 ms`) conforme al datasheet de FocalTech (`t_rst_to_report ≤ 300 ms`) para asegurar que el MCU interno del `FT6336U` complete su arranque antes de acceder por I2C. *(Hallazgo en silicio: con `100 ms`, los registros `0xA3/0xA6/0xA8` leían `0x00` por estar aún en arranque; al elevarlo a `300 ms` y verificar `ChipID != 0x00` antes de configurar registros, respondieron `0x64 / 0x12 / 0x11` de inmediato).*
3. Escanea todas las direcciones válidas de 7 bits (`0x08` a `0x77`) con `I2C_Bus_IsDeviceReady()` y reporta en `USART1` cada dispositivo detectado (esperado: `0x38` / HAL `0x70`).
4. Invoca `FT6336U_Init()`, configurando modo `WORKING`, potencia `ACTIVE`, umbral `TH_GROUP = 22`, período activo `12 ms` (~83 Hz) e interrupción en modo `POLLING`, y lee los registros de diagnóstico:
   - `CIPHER` (`0xA3`): esperado `0x64` (o `0x06` en silicio legacy)
   - `FIRMID` (`0xA6`): versión de firmware
   - `FOCALTECH_ID` (`0xA8`): esperado `0x11`
5. **Degradación controlada:** Si el táctil no responde, registra una advertencia en consola pero permite que el display siga operando normalmente.

### 3.2 Transformación sin números mágicos (`HMI_Manager_GetTouch`)
El digitalizador `FT6336U` reporta siempre coordenadas nativas en formato **Portrait** (`rawX ∈ [0..319]`, `rawY ∈ [0..479]`). Para sincronizarlas con la orientación activa del `ST7796S`, `HMI_Manager_GetTouch()` deriva los límites dinámicamente desde `hLcd.init.width - 1` (`maxRawX`) y `hLcd.init.height - 1` (`maxRawY`) mediante `HMI_InvertAxis()`:

| Orientación activa | `screenX` | `screenY` |
| :--- | :---: | :---: |
| `PORTRAIT` (`320×480`) | `rawX` | `rawY` |
| `LANDSCAPE` (`480×320`) *(activa)* | `rawY` | `maxRawX - rawX` |
| `PORTRAIT_INVERTED` (`320×480`) | `maxRawX - rawX` | `maxRawY - rawY` |
| `LANDSCAPE_INVERTED` (`480×320`) | `maxRawY - rawY` | `rawX` |

### 3.3 Verificación visual e interactiva
- `HMI_Manager_RunSelfTest()` pinta marcadores en las **4 esquinas** del panel `Landscape 480×320`:
  - **Superior izquierda `(0, 0)`:** Verde
  - **Superior derecha `(464, 0)`:** Rojo
  - **Inferior izquierda `(0, 304)`:** Azul
  - **Inferior derecha `(464, 304)`:** Amarillo
- En `main.c` (`USER CODE BEGIN 3`), cada `20 ms` (50 Hz) se consulta `HMI_Manager_GetTouch()`: al tocar cualquier punto se imprime `TOUCH: Raw(x, y) -> Screen(x, y)` por `USART1` y se dibuja un marcador cian de `6×6 px` (`HMI_Manager_DrawTouchMarker()`) exactamente debajo del dedo usando `SPI1 + DMA1_Stream0`.

---

## 4. Bitácora de Compilación y Prueba en Hardware

### 4.1 Compilación (`Debug`, CMake + Ninja)

- **Resultado:** `0 errores`, `0 warnings` en todos los archivos del proyecto.

| Región de Memoria | Utilizado | Capacidad Total | Porcentaje |
| :--- | :---: | :---: | :---: |
| **`FLASH` (Interna H750)** | `78,036 B` | `128 KB` | `59.54 %` |
| **`DTCMRAM`** | `11,344 B` | `128 KB` | `8.65 %` |
| **`RAM` (AXI D1)** | `0 B` | `512 KB` | `0.00 %` |
| **`RAM_D2` (`.dma_buffer`)** | `19,200 B` | `288 KB` | `6.51 %` |

### 4.2 Prueba en silicio (`I2C1` + `FT6336U` — Verificado en hardware)

Salida real capturada por consola serial (`USART1` a `115200 8N1`) sobre la placa **FANKE FK750M1-VBT6 V1.1**:

```text
==================================================
    STM32H750 Colorimeter 2.0 Hub Started         
==================================================

[STORAGE] Inicializando Winbond W25Q64JV sobre QUADSPI...
[STORAGE] OK | JEDEC: 0xEF4017 | UID: 00000000-DF62A018 | QE=1
[HMI] Inicializando TFT ST7796S (SPI1 @ 25 MHz + DMA1_Stream0)...
[HMI] OK | Resolucion: 480x320 | IPS=1 | Orden=BGR | DMA Buf @ 0x30000000 (19200 B)
[HMI-I2C] Escaneando bus I2C1 (7-bit: 0x08..0x77)...
 -> Dispositivo I2C detectado: 7-bit 0x38 (8-bit HAL: 0x70)
[HMI] OK | FT6336U listo | ChipID(0xA3)=0x64 | FirmID(0xA6)=0x12 | VendID(0xA8)=0x11

--- HMI_Manager Self-Test (ST7796S SPI1 + DMA1_Stream0) ---
[OK]    DMA Fill ROJO  (0xF800) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill VERDE (0x07E0) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill AZUL  (0x001F) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill BLANCO(0xFFFF) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    DMA Fill NEGRO (0x0000) | 307200 B en 99 ms (3.10 MB/s, 16 IRQs)
[OK]    Patron visual DMA completado | Total IRQs DMA1/SPI1: 98
[HMI]   Toca la pantalla para verificar coordenadas y pintar marcadores...
-----------------------------------------------------------

TOUCH: Raw(83, 155) -> Screen(155, 236)
TOUCH: Raw(243, 93) -> Screen(93, 76)
TOUCH: Raw(209, 195) -> Screen(195, 110)
```

**Validaciones confirmadas en hardware:**
- **Identificación completa FocalTech:** `ChipID = 0x64`, `FirmID = 0x12`, `VendID = 0x11` sobre `I2C1` (`0x38` 7-bit) a `400 kHz`.
- **Alineación táctil-visual 1:1 en Landscape (`480×320`):** Cada marcador cian de `6×6 px` dibujado por `SPI1 + DMA1_Stream0` aparece exactamente debajo del dedo sin inversión ni desfase de ejes.
- **Coexistencia integral verificada:** `QUADSPI` (`W25Q64JV` @ 60 MHz), `SPI1 + DMA1_Stream0` (`ST7796S` @ 25 MHz en `RAM_D2`) e `I2C1` (`FT6336U` @ 400 kHz) operan simultáneamente sin conflictos de pines ni de MPU.
