# 07. Arquitectura Bootloader XIP (`0x08000000`), Aplicación QSPI (`0x90000000`) y External Loader (`.stldr`)

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Placa base:** FANKE `FK750M1-VBT6 V1.1` (`STM32H750VBT6` @ 480 MHz + Winbond `W25Q64JV` 8 MB)  
**Rama de desarrollo:** `feature/qspi-xip-bootloader`  
**Prerrequisitos documentales:**
- [02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md](./02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md)
- [03_Arquitectura_y_Driver_QSPI_W25Q64_STM32H750.md](./03_Arquitectura_y_Driver_QSPI_W25Q64_STM32H750.md)
- [04_Integracion_Display_ST7796S_SPI_DMA_STM32H750.md](./04_Integracion_Display_ST7796S_SPI_DMA_STM32H750.md)

---

## 1. Visión General de la Arquitectura Multi-Target

El microcontrolador **STM32H750VBT6** (*Value Line*) cuenta con **128 KB** de Flash interna garantizada (`0x08000000`) y está diseñado por STMicroelectronics para ejecutar aplicaciones ricas (LVGL v9, EEZ Studio, tablas de color, fuentes e imágenes) directamente desde memoria NOR Flash externa QSPI en modo **eXecute-In-Place (XIP)** mapeada en **`0x90000000`**.

Para lograr un flujo profesional tanto en desarrollo (ST-LINK / STM32CubeProgrammer) como en campo/PCB final (actualización por UART sin programador externo), el repositorio compila **4 presets CMake independientes** compartiendo el mismo árbol HAL y el mismo driver verificado `Core/W25Q64/w25q64_qspi.c`:

```mermaid
flowchart TD
    subgraph FlashInt["Flash Interna STM32H750 (128 KB @ 0x08000000)"]
        BL["STM32H750_Bootloader.elf (21.8 KB)<br/>1) Reloj 480 MHz + QUADSPI @ 60 MHz<br/>2) Ventana UART 'QFLH' 800 ms (CRC-32)<br/>3) MPU R0/R1/R2 + I-Cache + D-Cache<br/>4) VTOR = 0x90000000 -> Salto a App XIP"]
    end

    subgraph FlashExt["Winbond W25Q64JV Externa (8 MB @ 0x90000000)"]
        APP["0x90000000 .. 0x907FDFFF (8,184 KB)<br/>STM32H750_Colorimeter_XIP.elf (82.4 KB = 0.98%)<br/>ST7796S DMA + FT6336U + OPT4048 + Futuro LVGL/Pantone"]
        CALIB["0x907FE000 (4 KB)<br/>Calibracion W/K"]
        TEST["0x907FF000 (4 KB)<br/>Self-Test QSPI"]
    end

    subgraph PC["Flujo de Grabacion desde PC"]
        STLINK["ST-LINK + STM32CubeProgrammer<br/>usando W25Q64JV_FK750M1_STM32H750.stldr (5.5 KB SRAM)"]
        PY["Tools/flash_qspi.py por COM5<br/>Protocolo binario 'QFLH' + CRC-32"]
    end

    STLINK -->|"Graba Bootloader @ 0x08000000"| BL
    STLINK -->|"Graba App XIP @ 0x90000000"| APP
    PY -->|"Actualiza App XIP via USART1"| BL
    BL -->|"Salto XIP limpio"| APP
```

---

## 2. Presets CMake y Artefactos Compilados

Todos los presets están definidos en [CMakePresets.json](../CMakePresets.json) y orquestados en [CMakeLists.txt](../CMakeLists.txt) sin modificar ningún archivo generado por CubeMX:

| Preset CMake | Variable `COLORIMETER_TARGET` | Artefacto Principal | Dirección Base | Memoria Usada |
| :--- | :--- | :--- | :---: | :--- |
| **`Bootloader`** | `BOOTLOADER` | `build/Bootloader/STM32H750_Bootloader.{elf,bin,hex}` | `0x08000000` | `FLASH: 21,772 B / 128 KB (16.61%)` |
| **`App_XIP`** | `APP_XIP` | `build/App_XIP/STM32H750_Colorimeter_XIP.{elf,bin,hex}` | `0x90000000` | `FLASH: 82,364 B / 8,184 KB (0.98%)` |
| **`ExternalLoader`** | `EXTERNAL_LOADER` | `build/ExternalLoader/W25Q64JV_FK750M1_STM32H750.stldr` | `0x24000004` *(SRAM)* | `RAM: 5,540 B / 128 KB (4.23%)` |
| **`Debug`** *(respaldo)* | `APP_INTERNAL` | `build/Debug/STM32H750VBTx_Colorimeter.{elf,bin,hex}` | `0x08000000` | `FLASH: 90,444 B / 128 KB (69.00%)` |

---

## 3. Reglas Críticas de Ingeniería para Ejecución XIP en Cortex-M7

1. **Secuencia de traspaso del Bootloader ([boot_main.c](../Bootloader/boot_main.c)):**
   - Inicializa reloj a **480 MHz**, `QUADSPI` a **60 MHz** y `W25Q64JV` en modo Memory-Mapped (`0xEB`).
   - Configura las **3 regiones MPU antes de habilitar `D-Cache`**:
     - **Región 0:** `0x00000000`, `4 GB` (`SRD=0x87`, `NO_ACCESS` *background*).
     - **Región 1:** `0x90000000`, `8 MB` (`FULL_ACCESS`, `EXEC_ENABLE`, `CACHEABLE`, `BUFFERABLE`).
     - **Región 2:** `0x30000000`, `256 KB` (`FULL_ACCESS`, `TEX=1, C=0, B=0`, *Normal Non-Cacheable* para `DMA1_Stream0` en `RAM_D2`) + habilitación de relojes `D2SRAM1/2/3`.
   - Valida el puntero de pila (`SP` en `DTCMRAM` o `AXI SRAM`, alineado a 8 B) y el vector de Reset (`0x90000001..0x907FDFFF`, bit Thumb = 1) en `0x90000000`.
   - Detiene `SysTick`, limpia todas las IRQs en NVIC, habilita **`I-Cache`** y **`D-Cache`** L1, fija **`SCB->VTOR = 0x90000000`**, carga `MSP` y salta a `Reset_Handler`.

2. **Aislamiento XIP de la Aplicación ([XIP_App/](../XIP_App/)):**
   - [STM32H750xx_QSPI_XIP.ld](../XIP_App/STM32H750xx_QSPI_XIP.ld): mapea `FLASH` en `0x90000000` (`LENGTH = 8184K`), dejando libres los sectores `0x7FE000` (Calibración W/K) y `0x7FF000` (Self-Test).
   - [system_stm32h7xx_xip.c](../XIP_App/system_stm32h7xx_xip.c): sustituye al `system_stm32h7xx.c` de CubeMX para **NO** apagar `PLL1` ni revertir `SCB->VTOR` a `0x08000000`, y provee `ExitRun0Mode()` no destructivo.
   - [main_xip.c](../XIP_App/main_xip.c): habilita interrupciones (`__enable_irq()`), inicializa solo periféricos de aplicación (`GPIO`, `DMA`, `SPI1`, `I2C1`, `I2C2`, `USART1`) sin reiniciar `QUADSPI`, y adjunta `StorageManager` en modo XIP mediante `StorageManager_AttachXip()`.

3. **External Loader `.stldr` sin interrupciones ([ExternalLoader/](../ExternalLoader/)):**
   - `STM32CubeProgrammer` ejecuta `Init()`, `SectorErase()`, `Write()`, `MassErase()` y `Verify()` en AXI SRAM (`0x24000004`) con las interrupciones globales deshabilitadas.
   - [Loader_Src.c](../ExternalLoader/Loader_Src.c) limpia manualmente `.bss` dentro de `Init()`, corre sobre `64 MHz HSI` (dividido a `32 MHz` en QSPI, sin depender de PLLs), implementa `HAL_GetTick()` mediante *polling* puro sobre `SysTick->CTRL[COUNTFLAG]` (timing exacto de 1 ms con cero IRQs) y usa borrado por bloques de `64 KB` (`0xD8`) cuando la alineación lo permite.

---

## 4. Guía Paso a Paso para Probar en Hardware

### Paso 1 — Grabar el Bootloader en Flash interna (`0x08000000`) *(una sola vez)*
Con **STM32CubeProgrammer** (o ST-LINK), graba:
- Archivo: `build\Bootloader\STM32H750_Bootloader.hex` (o `.elf` en `0x08000000`).

Al reiniciar y abrir `COM5` (`115200 8N1`), verás el banner del Bootloader detectando `W25Q64JV` (`0xEF4017`) y esperando la App XIP.

### Paso 2 — Grabar la Aplicación XIP en `W25Q64JV` (`0x90000000`) por cualquiera de los dos métodos

#### Método A: Por UART (`COM5`) usando `Tools/flash_qspi.py` *(sin copiar nada a Program Files)*
Cierra el monitor serial de `COM5` y ejecuta desde PowerShell en `D:\STM32_Projects\STM32H750VBTx_Colorimeter`:
```powershell
python Tools\flash_qspi.py --port COM5 --bin build\App_XIP\STM32H750_Colorimeter_XIP.bin
```
*(Si el Bootloader ya pasó la ventana de 800 ms, presiona el botón **RESET** de la FK750M1 mientras el script dice `Esperando Bootloader...`)*.  
El script borrará los sectores exactos (~128 KB), escribirá la imagen de ~82 KB con verificación CRC-32 bloque a bloque en unos segundos y el Bootloader saltará automáticamente a `0x90000000`.

#### Método B: Por ST-LINK en STM32CubeProgrammer usando nuestro `.stldr`
1. Copia (como Administrador):
   ```powershell
   Copy-Item "D:\STM32_Projects\STM32H750VBTx_Colorimeter\build\ExternalLoader\W25Q64JV_FK750M1_STM32H750.stldr" `
             "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\ExternalLoader\"
   ```
2. Abre **STM32CubeProgrammer** → pestaña **EL (External Loaders)** → busca y marca **`W25Q64JV_FK750M1_H750`**.
3. Conecta el ST-LINK y programa `build\App_XIP\STM32H750_Colorimeter_XIP.hex` (o `.elf`) — automáticamente se grabará en `0x90000000` y al presionar Reset el Bootloader arrancará la App XIP.

### Resultado esperado en consola (`COM5`, `115200 8N1`)
Primero aparece el banner del **Bootloader** saltando a `0x90000000`, e inmediatamente el banner de la **App XIP**:
```text
==================================================
   STM32H750 Colorimeter 2.0 - QSPI XIP Bootloader
==================================================
[STORAGE] OK | JEDEC: 0xEF4017 | UID: 00000000-DF62A018 | QE=1
[BOOT] Saltando a App XIP @ 0x90000000 (SP=0x20020000, Reset=0x9000xxxx)...

==================================================
  STM32H750 Colorimeter 2.0 [XIP @ 0x90000000]    
  SYSCLK: 480 MHz | I-Cache=1 | D-Cache=1         
==================================================
```
Seguido de todo el subsistema HMI (`ST7796S` DMA @ 99 ms + `FT6336U`) y `OPT4048` (`I2C2`) corriendo **directamente desde la W25Q64JV con 99 % de los 8 MB libres**.

---

## 5. Flujo Diario de Desarrollo y Garantías de Seguridad (Sin Riesgo de *Brick*)

### 5.1 Qué se hace una sola vez vs. el flujo cotidiano
- **Una sola vez:**
  1. Grabar `STM32H750_Bootloader.hex` en la Flash interna (`0x08000000`).
  2. Copiar `W25Q64JV_FK750M1_STM32H750.stldr` en `STM32CubeProgrammer\bin\ExternalLoader\`.
- **En el día a día (con ST-LINK + STM32CubeProgrammer):**
  1. Marcar la casilla **`W25Q64JV_FK750M1_H750`** en la pestaña **EL (External Loaders)**.
  2. Cargar **`STM32H750_Colorimeter_XIP.elf`** (o `.hex`) y pulsar **Start Programming** normalmente: CubeProgrammer detecta la dirección `0x90000000` y escribe en la `W25Q64JV` sin tocar el Bootloader de `0x08000000`.
- **Plan B sin ST-LINK (campo / carcasa 3D cerrada):** usar `python Tools\flash_qspi.py --port COM5 --bin build\App_XIP\STM32H750_Colorimeter_XIP.bin` a través de `USART1`.

### 5.2 Seguridad y procedimiento de reversión
El esquema Bootloader + XIP es **100 % reversible** y **no puede inutilizar el STM32H750**:
- **Option Bytes intactos:** el Bootloader nunca modifica `RDP` (*Read-Out Protection*), ni `BOOT_ADD0`, ni deshabilita los pines `SWD` (`PA13`/`PA14`).
- **Validación previa al salto:** `Boot_IsValidVectorTable()` comprueba que `SP` apunte a RAM (`DTCMRAM`/`AXI SRAM`, alineado a 8 B) y que `Reset_Handler` resida en `0x90000001..0x907FDFFF` con bit Thumb en `1` antes de saltar; si la Flash externa está vacía o corrupta, el Bootloader permanece seguro esperando en consola.
- **Recuperación instantánea ante cualquier error:** si una aplicación experimental en `0x90000000` entrara en `HardFault`, basta conectar el ST-LINK en STM32CubeProgrammer con **`Mode: Under Reset`** y volver a programar `build\Debug\STM32H750VBTx_Colorimeter.hex` en `0x08000000` (o grabar una nueva App XIP en `0x90000000`).

---

## 6. Bitácora de Verificación en Silicio (Verificado en Hardware)

### 6.1 Grabación UART CRC-32 en `W25Q64JV` (`Tools/flash_qspi.py` por `COM5`)

```text
============================================================
  STM32H750 Colorimeter 2.0 - W25Q64JV UART QSPI Flasher
============================================================
  Puerto  : COM5 @ 115200 bps
  Archivo : build\App_XIP\STM32H750_Colorimeter_XIP.bin
  Tamano  : 82,364 bytes (80.43 KB)
  Offset  : 0x000000 (XIP 0x90000000)
  CRC-32  : 0xF31B5AA8
============================================================
[1/4] Esperando Bootloader en modo 'QFLH'...
[OK]   Handshake 'RDY!' recibido.
[2/4] Enviando cabecera y borrando bloques/sectores en W25Q64JV...
[OK]   Borrado completado ('ERS!').
[3/4] Transmitiendo y verificando bloques de 4 KB...
       Progreso: 100.0% (82,364/82,364 B) |  10.9 KB/s
[4/4] Esperando verificacion CRC-32 global...
[OK]   Imagen grabada y verificada al 100% en 7.38 s. Bootloader saltando a XIP!
```

### 6.2 Arranque Bootloader (`0x08000000`) → Ejecución XIP (`0x90000000` @ 480 MHz con I/D-Cache)

```text
==================================================
   STM32H750 Colorimeter 2.0 - QSPI XIP Bootloader
==================================================
[STORAGE] Inicializando Winbond W25Q64JV sobre QUADSPI...
[STORAGE] OK | JEDEC: 0xEF4017 | UID: 00000000-DF62A018 | QE=1
[BOOT] Ventana UART (800 ms) para actualizador 'QFLH'...
[BOOT] Saltando a App XIP @ 0x90000000 (SP=0x20020000, Reset=0x9000A429)...

==================================================
  STM32H750 Colorimeter 2.0 [XIP @ 0x90000000]    
  SYSCLK: 480 MHz | I-Cache=1 | D-Cache=1       
==================================================

[STORAGE] Adjuntado en modo XIP activo (0x90000000, 8 MB via Bootloader)
[HMI] OK | Resolucion: 480x320 | IPS=1 | Orden=BGR | DMA Buf @ 0x30000000 (19200 B)
[HMI] OK | FT6336U listo | ChipID(0xA3)=0x64 | FirmID(0xA6)=0x12 | VendID(0xA8)=0x11
[OK]    DMA Fill ROJO..NEGRO | 307200 B en 99-100 ms (3.07-3.10 MB/s, 16 IRQs)
[OK]    Patron visual DMA completado | Total IRQs DMA1/SPI1: 98
[OPT4048] OK | DeviceID=0x0821 | Addr=0x44 | CCM 3x3=ON | Periodo=500 ms
[OPT4048 #1] Lux=   60.3 | Y=1.7% | xy=(0.5189, 0.3791) | CCT= 1855 K | sRGB=( 62, 25,  9 #3E1909)
```

**Hitos confirmados en silicio:**
- **Zero-error XIP Boot & Execution:** El `STM32H750VBT6` arrancó desde `0x08000000`, validó la tabla de vectores (`SP=0x20020000`, `Reset=0x9000A429`) y ejecutó la aplicación completa a **480 MHz** directamente desde la `W25Q64JV` (`0x90000000`).
- **Coherencia de caché verificada (`I-Cache=1 | D-Cache=1`):** Con ambas cachés L1 habilitadas, el display `ST7796S` mantuvo **`99 ms / 3.10 MB/s`** sobre `SPI1 + DMA1_Stream0` gracias a la **MPU Región 2** (*Non-Cacheable* en `RAM_D2 @ 0x30000000`).
- **Espacio disponible para el resto del proyecto:** **`8,101 KB` (~7.91 MB) libres** en `W25Q64JV` para integrar **LVGL v9 + EEZ Studio + catálogo completo de 3,656 colores Pantone (`104.6 KB`) + modos Reflectivo y Emisivo unificados**.
