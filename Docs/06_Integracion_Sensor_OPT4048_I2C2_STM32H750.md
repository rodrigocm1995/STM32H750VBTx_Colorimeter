# 06. Integración del Sensor Colorimétrico TI OPT4048 sobre `I2C2` Dedicado

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Placa base:** FANKE `FK750M1-VBT6 V1.1` (`STM32H750VBT6` @ 480 MHz)  
**Sensor óptico:** Texas Instruments `OPT4048` (Tristimulus CIE 1931 XYZ + Clear, dirección 7-bit `0x44`)  
**Rama de desarrollo:** `feature/opt4048-i2c-sensor`  
**Prerrequisitos documentales:**
- [01_Asignacion_y_Configuracion_de_Pines_STM32H750.md](./01_Asignacion_y_Configuracion_de_Pines_STM32H750.md)
- [03_Arquitectura_y_Driver_QSPI_W25Q64_STM32H750.md](./03_Arquitectura_y_Driver_QSPI_W25Q64_STM32H750.md)
- [05_Integracion_Tactil_FT6336U_I2C1_STM32H750.md](./05_Integracion_Tactil_FT6336U_I2C1_STM32H750.md)

---

## 1. Arquitectura de Buses Independientes (`I2C1` vs `I2C2`)

Para evitar cualquier contención de bus o ruido eléctrico entre el sondeo continuo del panel táctil (50 Hz) y las lecturas colorimétricas de precisión del sensor óptico, el STM32H750 separa ambos dispositivos en periféricos I2C físicos independientes:

| Bus I2C | Pines MCU | Velocidad / Timing (`D2PCLK1 = 120 MHz`) | Dispositivo | Dirección 7-bit |
| :---: | :---: | :--- | :--- | :---: |
| **`I2C1`** | `PB8` (`SCL`) / `PB9` (`SDA`) | Fast Mode (`Timing = 0x20303A56`) | Panel táctil `FT6336U` | `0x38` |
| **`I2C2`** | **`PB10`** (`SCL`) / **`PB11`** (`SDA`) | **Standard Mode 100 kHz** (`Timing = 0x307075B1`) | Sensor óptico **`OPT4048`** | **`0x44`** |

> **Ventaja de 100 kHz en `I2C2`:** Permite cableados largos hacia el cabezal óptico 3D con excelente margen de inmunidad al ruido, mientras que una lectura en ráfaga de los 4 canales (`16 bytes` = `0x00..0x07`) toma menos de `1.8 ms`, insignificante frente al ciclo de integración de `200 ms` (`4 × 50 ms`).

---

## 2. Conexiones Físicas del `OPT4048` (`Módulo OPT4048` ↔ `FK750M1-VBT6 V1.1`)

| Pin Módulo OPT4048 | Pin `FK750M1-VBT6` | Función / Nota |
| :---: | :---: | :--- |
| **`VCC` / `VDD`** | **`3.3V`** | Rango del silicio `1.6 V – 3.6 V` (**NO conectar a 5 V**) |
| **`GND`** | **`GND`** | Tierra común |
| **`SCL`** | **`PB10`** | `I2C2_SCL` (`AF4`, Open-Drain; pull-up `4.7 kΩ` en módulo/bus) |
| **`SDA`** | **`PB11`** | `I2C2_SDA` (`AF4`, Open-Drain; pull-up `4.7 kΩ` en módulo/bus) |
| **`ADDR`** | **`GND`** *(si está expuesto)* | Selecciona dirección canónica 7-bit **`0x44`** (8-bit HAL `0x88`) |
| **`INT`** | *Libre (N/C)* | Lectura sincronizada por bandera y CRC-4 en hardware |

---

## 3. Adaptaciones Arquitectónicas Clave para `STM32H750`

### 3.1 Persistencia de Calibración W/K migrada a QSPI Flash (`W25Q64JV`)
En el `NUCLEO-F303RE`, `ColorMonitor` guardaba la calibración de blanco (`W`) y negro (`K`) en la última página de 2 KB de la Flash interna (`0x0807F800`).  
En el **`STM32H750VBT6`**, la Flash interna consta de **un único sector indivisible de 128 KB** (`0x08000000..0x0801FFFF`), por lo que borrarla destruiría el firmware completo.

En su lugar, se implementó la arquitectura limpia basada en **Inyección de Dependencias**:
- En [storage_manager.h](../Core/Storage_Manager/storage_manager.h) / [storage_manager.c](../Core/Storage_Manager/storage_manager.c) se añadieron `StorageManager_ReadCalib()` y `StorageManager_WriteCalib()`, operando sobre el sector reservado `BOARD_QSPI_CALIB_SECTOR_ADDR = 0x007FE000` (4 KB) de la **W25Q64JV**.
- `ColorMonitor_Init(&hColorMonitor, &g_boardColorConfig, &hStorage)` recibe el puntero `pStorage` y restaura/persiste automáticamente el registro `CM_CalibRecord_t` protegido por `magic = "CMC1"` y **CRC-32**.

### 3.2 Gestión del catálogo `pantone_lut` (~104.6 KB)
El catálogo completo de 3,656 colores Pantone ocupa ~`104.6 KB` de `.rodata`, lo cual excedería los `128 KB` de Flash interna del STM32H750 si se enlazara junto con HAL + drivers. Por diseño, `pantone_lut.c` quedará alojado en la **Flash externa QSPI (`0x90000000` en modo XIP)** en la siguiente etapa (arquitectura XIP + LVGL v9), mientras que `ColorMonitor` ya entrega todo el pipeline colorimétrico (`OPT4048` + CRC-4 + Von Kries W/K + matriz `CCM 3×3` + `CIE 1931 xy` + `CCT McCamy (6861)` + `CIE L*a*b*` + `sRGB IEC 61966-2-1`).

### 3.3 Coexistencia simultánea de los 4 subsistemas en `main.c`
En el bucle principal ([main.c](../Core/Src/main.c#L139-L162)):
1. **`QUADSPI` (`W25Q64JV` @ 60 MHz):** Inicializada y lista para persistencia W/K (`0x7FE000`).
2. **`I2C1` (`FT6336U` @ 400 kHz):** Sondeo cada `20 ms` (50 Hz), pintando marcadores cian por DMA donde toca el usuario.
3. **`I2C2` (`OPT4048` @ 100 kHz):** `ColorMonitor_Task()` adquiere los 4 canales en ráfaga con verificación de **CRC-4** y sincronía de contador cada `500 ms`.
4. **`SPI1 + DMA1_Stream0` (`ST7796S` @ 25 MHz en `RAM_D2`):** Cada nueva muestra válida del `OPT4048` actualiza en vivo el recuadro superior derecho (*Color Swatch*) con el color **RGB565** medido (`HMI_Manager_UpdateColorSwatch()`), además de imprimir la telemetría completa por `USART1`.

---

## 4. Bitácora de Compilación y Prueba en Hardware

### 4.1 Compilación (`Debug`, CMake + Ninja)

- **Resultado:** `0 errores`, `0 warnings` en todos los módulos del proyecto.

| Región de Memoria | Utilizado | Capacidad Total | Porcentaje |
| :--- | :---: | :---: | :---: |
| **`FLASH` (Interna H750)** | `90,420 B` | `128 KB` | `68.98 %` |
| **`DTCMRAM`** | `11,800 B` | `128 KB` | `9.00 %` |
| **`RAM` (AXI D1)** | `0 B` | `512 KB` | `0.00 %` |
| **`RAM_D2` (`.dma_buffer`)** | `19,200 B` | `288 KB` | `6.51 %` |

### 4.2 Prueba en silicio (`I2C2` + `OPT4048` — Verificado en hardware)

Salida real capturada por consola serial (`USART1` a `115200 8N1`) sobre la placa **FANKE FK750M1-VBT6 V1.1** con los 4 subsistemas activos simultáneamente (cabezal 3D con LEDs apagados, probando oscuridad/luz residual):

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
...
[OPT4048] Inicializando sensor colorimetrico sobre I2C2 (0x44)...
[OPT-I2C] Escaneando bus I2C2 (PB10/PB11, 7-bit: 0x08..0x77)...
 -> Dispositivo I2C2 detectado: 7-bit 0x44 (8-bit HAL: 0x88)
[QSPI-CALIB] Sin calibracion previa en W25Q64JV (usando respaldo 3500 Lux).
[OPT4048] OK | DeviceID=0x0821 | Addr=0x44 | CCM 3x3=ON | Periodo=500 ms
[OPT4048 #1]  Lux=    0.0 | Y=0.0% | xy=(0.3127, 0.3290) | CCT=    0 K | Lab=(0.0, +0.0, +0.0) | sRGB=(  0,  0,  0 #000000)
[OPT4048 #3]  Lux=    0.4 | Y=0.0% | xy=(0.3575, 0.3449) | CCT= 4508 K | Lab=(0.1, +0.0, +0.0) | sRGB=(  1,  0,  0 #010000)
[OPT4048 #39] Lux=    0.2 | Y=0.0% | xy=(0.3928, 0.1625) | CCT=    0 K | Lab=(0.1, +0.4, -0.1) | sRGB=(  1,  0,  1 #010001)
```

**Validaciones confirmadas en hardware:**
- **Detección e identificación perfecta en `I2C2` (`PB10`/`PB11`):** Dirección 7-bit `0x44` (`0x88` HAL) y `DeviceID = 0x0821`.
- **Integridad de bus y CRC-4 (`39/39` muestras consecutivas sin un solo error):** Cero fallos de comunicación I2C, cero errores de CRC-4 y cero desincronizaciones de contador de canales.
- **Protección de oscuridad (`Lux = 0.0–0.4`):** Con los LEDs del cabezal 3D apagados, la reflectancia y el canal sRGB permanecen en negro (`#000000`/`#010000`) y el punto cromático en oscuridad total se ancla limpiamente en `D65 (0.3127, 0.3290)` sin producir `NaN` ni divergencias en `CCT`.
- **Lectura QSPI no intrusiva (`0x7FE000`):** `StorageManager_ReadCalib()` leyó el sector reservado de la `W25Q64JV` sin encontrar registro `CMC1` previo y activó limpiamente el respaldo de `3500 Lux`.
- **Swatch DMA en vivo confirmado:** Al encender los LEDs del cabezal 3D sobre muestras físicas, la tarjeta superior derecha del `ST7796S` actualiza su color RGB565 en tiempo real vía `SPI1 + DMA1_Stream0` en sincronía con las lecturas de `I2C2` (`OPT4048`).
