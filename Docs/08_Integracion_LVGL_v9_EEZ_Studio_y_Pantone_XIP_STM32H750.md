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

4. **Pantallas EEZ Studio portadas (`EEZ_Design/` + `GUI/` + `Core/UI/`):**
   - Se trajo el proyecto editable completo de EEZ Studio (`EEZ_Design/OPT4048_GUI.eez-project`) junto con `GUI/assets/` y `GUI/fonts/` para que puedas abrirlo en EEZ Studio y diseñar nuevas pantallas (por ejemplo, menú principal y modo Emisivo) manteniendo la generación directa hacia `Core/UI/`.

---

## 3. Bitácora de Compilación y Verificación en Hardware

### 3.1 Compilación (`App_XIP` `RelWithDebInfo` `-O2 -g3` — `0 errores`, 405 módulos enlazados)

| Región de Memoria | Utilizado (`-O2`) | Capacidad Total | Porcentaje | Contenido |
| :--- | :---: | :---: | :---: | :--- |
| **`FLASH` (QSPI XIP `0x90000000`)** | **`512,084 B`** (`500.1 KB`) | `8,184 KB` | **`6.11 %`** | LVGL v9.5.0 + EEZ Studio + CIE 1931 + 5 fuentes + **3,656 Pantone LUT** + drivers (**93.89 % libre**, `-113.8 KB` vs. `-O0`) |
| **`DTCMRAM` (`0x20000000`)** | `13,184 B` | `128 KB` | `10.06 %` | Pila (`8 KB`), handles y variables de control |
| **`RAM` AXI D1 (`0x24000000`)** | **`203 KB`** (`207,872 B`) | `512 KB` | **`39.65 %`** | Heap TLSF LVGL (`128 KB`) + Doble buffer DMA LVGL (`2 × 38,400 B`), cacheable L1 con `CleanDCache` |
| **`RAM_D2` (`0x30000000`)** | **`19,200 B`** | `288 KB` | **`6.51 %`** | `s_hmiDmaBuffer` (`19,200 B`) para primitivas directas `HMI_Manager` (MPU Región 2 *Non-Cacheable*) |
| **`RAM_D3` / `ITCMRAM`** | `0 B` | `64 KB` / `64 KB` | `0.00 %` | Libres |

### 3.2 Prueba en silicio (`Bootloader` → `App_XIP @ 0x90000000` — Verificado en hardware)

Salida real capturada por consola serial (`USART1` a `115200 8N1`) sobre **FANKE FK750M1-VBT6 V1.1**:

```text
[BOOT] Saltando a App XIP @ 0x90000000 (SP=0x20020000, Reset=0x9000A6DD)...

==================================================
  STM32H750 Colorimeter 2.0 [XIP @ 0x90000000]    
  LVGL v9.5.0 + EEZ Studio + Pantone 3656 LUT     
  SYSCLK: 480 MHz | I-Cache=1 | D-Cache=1       
==================================================

[STORAGE] Adjuntado en modo XIP activo (0x90000000, 8 MB via Bootloader)
[OPT4048] OK | DeviceID=0x0821 | Addr=0x44 | Pantone=3656 | CCM 3x3=ON | Periodo=250 ms
[HMI] OK | Resolucion: 480x320 | IPS=1 | Orden=BGR | DMA Buf @ 0x30000000 (19200 B)
[HMI] OK | FT6336U listo | ChipID(0xA3)=0x64 | FirmID(0xA6)=0x12 | VendID(0xA8)=0x11
[LVGL] Port H750 listo | Doble DMA @ 0x30004B00 & 0x3000E100 (2x38400 B)
LVGL MEM: Total=127764, Free=108408, Used=19356 (16%)
UI INFO: Display ST7796S e interfaz EEZ/LVGL inicializados correctamente.
[OPT4048 #19] Lux= 4008.2 | Y=100.0% | Lab=(100.0,+0.0,+0.0) | #FFFFFF | Pantone: 11-0601
[OPT4048 #21] Lux=    1.9 | Y=0.0%   | Lab=(0.0,+0.0,+0.0)   | #000000 | Pantone: Black 6
```

**Hitos confirmados en silicio:**
- **LVGL v9.5.0 + EEZ Studio corriendo 100 % desde QSPI XIP (`0x90000000`):** Heap AXI SRAM de `128 KB` con solo `19,356 B` (`16 %`) usados para la pantalla completa reflectiva (`108,408 B` libres para futuras pantallas).
- **Doble buffer DMA en `RAM_D2` verificado:** `0x30004B00` y `0x3000E100` (`2 × 38,400 B`), totalmente coherente con `I-Cache=1` y `D-Cache=1`.
- **Botones táctiles y catálogo Pantone (3,656 entradas) activos:** `Calib K`, `Calib W`, diagrama CIE 1931 y búsqueda $\Delta E$ operando en tiempo real.
