# 03. Arquitectura de Almacenamiento QSPI, Driver W25Q64JV y Control Dinámico de MPU

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Placa base:** FANKE `FK750M1-VBT6 V1.1` (`STM32H750VBT6` @ 480 MHz + Winbond `W25Q64JV` 8 MB)  
**Rama de desarrollo:** `feature/w25q64-qspi-driver`  
**Prerrequisitos documentales:**
- [01_Asignacion_y_Configuracion_de_Pines_STM32H750.md](./01_Asignacion_y_Configuracion_de_Pines_STM32H750.md)
- [02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md](./02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md)

---

## 1. Filosofía Arquitectónica y Organización de Carpetas

Al igual que en el proyecto de referencia `NUCLEO-F303_OPT4048_V2.0`, el subsistema de memoria externa se diseñó bajo cuatro principios estrictos de ingeniería embebida:

1. **Separación por capas (Layered Architecture):** El driver de silicio (`W25Q64`) no conoce ni la MPU del Cortex-M7 ni el mapa de sectores del colorímetro; el gestor (`Storage_Manager`) orquesta políticas del sistema; y la descripción física de la tarjeta vive aislada en `Board_Config`.
2. **Inyección de Dependencias (Dependency Injection):** Ningún módulo accede directamente a variables globales HAL (`hqspi`) de forma acoplada. Las dependencias se inyectan mediante punteros (`QSPI_HandleTypeDef *`, `const StorageManager_InitTypeDef *`), habilitando múltiples instancias y pruebas unitarias.
3. **Descriptores inmutables en Flash (`.rodata`):** Las direcciones reservadas y enlaces de hardware residen en estructuras `const` declaradas en `Core/Board_Config/`, consumiendo cero RAM.
4. **`main.c` minimalista:** El archivo generado por CubeMX únicamente inicializa periféricos HAL y delega todo el trabajo a los gestores de alto nivel dentro de los bloques `USER CODE BEGIN/END`.

### Árbol de archivos del subsistema

```text
STM32H750VBTx_Colorimeter/
├── Core/
│   ├── Board_Config/
│   │   ├── board_config.h          # Mapa de sectores reservados en Flash externa y extern const
│   │   └── board_config.c          # Instancia inmutable g_boardStorageConfig (.rodata)
│   ├── Storage_Manager/
│   │   ├── storage_manager.h       # API de alto nivel (Init, EnterXip, ExitXip, RunSelfTest)
│   │   └── storage_manager.c       # Control dinámico MPU Región 1 + validación integral QSPI
│   ├── W25Q64/
│   │   ├── w25q64_qspi.h           # Geometría, opcodes, tipos ST y prototipos del driver
│   │   └── w25q64_qspi.c           # Driver QuadSPI de bajo nivel (Indirecto + Memory-Mapped)
│   └── Src/
│       └── main.c                  # Punto de entrada limpio (USER CODE BEGIN 2 únicamente)
├── CMakeLists.txt                  # Integración con D:/STM32_Projects/stm32_helper.cmake
└── Docs/
    ├── 01_Asignacion_y_Configuracion_de_Pines_STM32H750.md
    ├── 02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md
    └── 03_Arquitectura_y_Driver_QSPI_W25Q64_STM32H750.md
```

### Diagrama de dependencias entre capas

```mermaid
flowchart TD
    Main["Core/Src/main.c<br/>(Orquestación minimalista)"]
    BC["Core/Board_Config/<br/>g_boardStorageConfig (.rodata)"]
    SM["Core/Storage_Manager/<br/>StorageManager + MPU Región 1"]
    DRV["Core/W25Q64/<br/>W25Q64_HandleTypeDef (Driver QSPI)"]
    HAL["STM32H7 HAL<br/>HAL_QSPI + HAL_MPU"]
    HW["Winbond W25Q64JV<br/>8 MB @ 60 MHz Quad I/O"]

    Main -->|"pasa &g_boardStorageConfig"| SM
    Main -.->|"lee extern const"| BC
    BC -->|"inyecta &hqspi y sectores"| SM
    SM -->|"compone hFlash"| DRV
    SM -->|"abre/cierra 0x90000000"| HAL
    DRV -->|"comandos 0x9F/0xEB/0x32/0x20"| HAL
    HAL <-->|"PB6, PB2, PD11, PD12, PE2, PD13"| HW
```

> **Integración con CMake:** En `CMakeLists.txt` se incluyó `D:/STM32_Projects/stm32_helper.cmake` (con `ENABLE_PRINTF_FLOAT ON`), el cual descubre automáticamente todos los subdirectorios bajo `Core/` (`Board_Config`, `Storage_Manager`, `W25Q64`) y enlaza la librería compartida `D:/STM32_Projects/Common/UART` (`console_uart`). Esto evita editar manualmente rutas de compilación cada vez que se agrega un módulo nuevo.

---

## 2. Mapa de Memoria de la Flash Externa W25Q64JV (8 MB)

La memoria **Winbond W25Q64JV** posee una capacidad total de **64 Mbit = 8 MB** (`0x000000` a `0x7FFFFF`) y se mapea en el espacio de direcciones del Cortex-M7 a partir de `0x90000000` cuando el periférico QUADSPI entra en modo **Memory-Mapped (XIP)**.

| Rango en Flash (offset) | Rango XIP en CPU | Tamaño | Constante en `board_config.h` | Uso asignado |
| :--- | :--- | :---: | :--- | :--- |
| `0x000000` – `0x7FDFFF` | `0x90000000` – `0x907FDFFF` | `8,184 KB` | *(Área general)* | Assets LVGL (fuentes, imágenes CIE, íconos) y futuro código XIP |
| `0x7FE000` – `0x7FEFFF` | `0x907FE000` – `0x907FEFFF` | `4 KB` | `BOARD_QSPI_CALIB_SECTOR_ADDR` | Parámetros persistentes de calibración (blanco/negro, CCM 3×3) |
| `0x7FF000` – `0x7FFFFF` | `0x907FF000` – `0x907FFFFF` | `4 KB` | `BOARD_QSPI_SELFTEST_SECTOR_ADDR` | Sector de diagnóstico no destructivo (`StorageManager_RunSelfTest`) |

### Geometría física del silicio (`w25q64_qspi.h`)

| Unidad | Constante | Tamaño | Operación asociada |
| :--- | :--- | :---: | :--- |
| **Página** | `W25Q64_PAGE_SIZE_BYTES` | `256 B` (`0x100`) | Unidad máxima de escritura continua (`0x32` / `0x02`) |
| **Sector** | `W25Q64_SECTOR_SIZE_BYTES` | `4 KB` (`0x1000`) | Unidad mínima de borrado (`0x20`) |
| **Bloque 64K** | `W25Q64_BLOCK_64K_SIZE_BYTES` | `64 KB` (`0x10000`) | Borrado rápido de bloques grandes (`0xD8`) |
| **Chip completo** | `W25Q64_FLASH_SIZE_BYTES` | `8 MB` (`0x800000`) | `2048` sectores de 4 KB = `32,768` páginas de 256 B |

> **¿Por qué reservar los dos últimos sectores (`0x7FE000` y `0x7FF000`)?**  
> Los assets gráficos y binarios XIP siempre crecen desde la dirección `0x000000` hacia arriba. Al ubicar la calibración y el sector de pruebas al **final** de los 8 MB, el `SelfTest` nunca sobrescribe contenido útil al inicio de la memoria y la calibración queda protegida ante actualizaciones de recursos gráficos.

---

## 3. Capa de Configuración de Placa (`Core/Board_Config/`)

### [board_config.h](../Core/Board_Config/board_config.h) y [board_config.c](../Core/Board_Config/board_config.c)

Centraliza los recursos físicos específicos de la tarjeta `FANKE FK750M1-VBT6 V1.1`:

```c
const StorageManager_InitTypeDef g_boardStorageConfig = {
    .pHqspi             = &hqspi,
    .selfTestSectorAddr = BOARD_QSPI_SELFTEST_SECTOR_ADDR,
    .calibSectorAddr    = BOARD_QSPI_CALIB_SECTOR_ADDR,
    .manageMpuRegion    = true
};
```

- Al ser `const`, el enlazador coloca `g_boardStorageConfig` directamente en la Flash interna (`.rodata`), sin ocupar `DTCMRAM`.
- Cuando se migre el firmware de la placa de pruebas `FK750M1-VBT6` a la **PCB definitiva del Colorímetro 2.0**, cualquier cambio de periférico o reubicación de sectores se modifica únicamente en este archivo sin tocar ni el driver ni el gestor.

---

## 4. Capa de Driver de Bajo Nivel (`Core/W25Q64/`)

### 4.1 Estructuras y Taxonomía ST (`w25q64_qspi.h`)

- **`W25Q64_StatusTypeDef`**: Códigos fuertemente tipados (`W25Q64_OK`, `W25Q64_ERR_PARAM`, `W25Q64_ERR_COMM`, `W25Q64_ERR_TIMEOUT`, `W25Q64_ERR_ID`, `W25Q64_ERR_STATE`, `W25Q64_ERR_ADDR`). Permite distinguir inmediatamente un error de bus (`ERR_COMM`) de un intento ilegal de escribir en modo Memory-Mapped (`ERR_STATE`) o de un desbordamiento fuera de los 8 MB (`ERR_ADDR`).
- **`W25Q64_ModeTypeDef`**: Lleva control interno de si el periférico está en `W25Q64_MODE_INDIRECT` o `W25Q64_MODE_MEMORY_MAPPED`.
- **`W25Q64_JedecIdTypeDef`**: Descompone el ID de 24 bits retornado por `0x9F` en `manufacturerId` (`0xEF`), `memoryType` (`0x40` para `IQ` o `0x70` para `IM`), `capacityId` (`0x17` = 64 Mbit) y `rawId` (`0x00EF4017` / `0x00EF7017`).
- **`W25Q64_HandleTypeDef`**: Encapsula el estado completo de una instancia de Flash (`pHqspi`, `jedecId`, `uniqueId[8]`, `mode`, `isInitialized`, `isQuadEnabled`).

### 4.2 Juego de instrucciones implementado y ancho de líneas

| Comando | Opcode | Instrucción | Dirección (24 bits) | Alternate / Dummy | Datos | Uso en el driver |
| :--- | :---: | :---: | :---: | :---: | :---: | :--- |
| **Enable Reset** | `0x66` | 1 línea | — | — | — | Secuencia de reinicio por software |
| **Reset Device** | `0x99` | 1 línea | — | — | — | Reinicio limpio al arrancar (útil tras reset del MCU) |
| **Read JEDEC ID** | `0x9F` | 1 línea | — | — | 1 línea (3 B) | Validación de presencia y capacidad (`0xEF4017`) |
| **Read Unique ID** | `0x4B` | 1 línea | — | 32 dummy (4 B) | 1 línea (8 B) | Número de serie único de fábrica (64 bits) |
| **Read SR1 / SR2 / SR3** | `0x05` / `0x35` / `0x15` | 1 línea | — | — | 1 línea (1 B) | Lectura de `BUSY`, `WEL` y `QE` |
| **Write Enable** | `0x06` | 1 línea | — | — | — | Habilita latch `WEL` antes de escribir/borrar |
| **Write SR2** | `0x31` | 1 línea | — | — | 1 línea (1 B) | Activa bit `QE` (bit 1 de SR2) si viene en 0 |
| **Sector Erase 4 KB** | `0x20` | 1 línea | 1 línea | — | — | Borra 4,096 bytes a `0xFF` (timeout 500 ms) |
| **Block Erase 64 KB** | `0xD8` | 1 línea | 1 línea | — | — | Borra 65,536 bytes a `0xFF` (timeout 2500 ms) |
| **Quad Page Program** | `0x32` | 1 línea | 1 línea | — | **4 líneas** (≤256 B) | Escritura rápida en 4 bits por ciclo de reloj |
| **Fast Read Quad I/O** | `0xEB` | 1 línea | **4 líneas** | **4 líneas** (`0xFF`, 2 clk) + **4 dummy** | **4 líneas** | Lectura Indirecta y modo **Memory-Mapped XIP** |

### 4.3 Decisiones técnicas críticas del driver

1. **Secuencia de `Fast Read Quad I/O (0xEB)` — ¿Por qué `0xFF` en Alternate Bytes y 4 Dummy Cycles?**  
   Según la hoja de datos de la `W25Q64JV` (sección *Fast Read Quad I/O `EBh`*):
   - Tras los 24 bits de dirección en 4 líneas (6 ciclos de reloj), la memoria espera **2 ciclos de bits de modo (`M7..M0`)** en 4 líneas seguidos de **4 ciclos dummy** (**6 ciclos totales** antes del primer byte de datos).
   - Al enviar `AlternateBytes = 0xFF` (`M5-M4 != 10b`), garantizamos que la memoria **NO** entre en *Continuous Read Mode* (XIP sin opcode). Así, al abortar el modo Memory-Mapped, el chip vuelve a aceptar comandos estándar de 1 línea (`0x9F`, `0x05`, `0x20`) de forma determinista y sin requerir pulsos de recuperación especiales.

2. **Segmentación multipágina automática en `W25Q64_WriteData()` (prevención de *Page Wrap-Around*)**  
   En una NOR Flash, si un comando `0x32` comienza en el offset `0xF0` de una página de 256 bytes e intenta escribir 300 bytes de golpe, el contador interno de columna de 8 bits se desborda al llegar a `0xFF` y **sobrescribe desde `0x00` de esa misma página**, corrompiendo los datos.  
   `W25Q64_WriteData()` calcula en cada iteración:
   $$\text{bytesToPageEnd} = 256 - (\text{addr} \bmod 256)$$
   $$\text{chunk} = \min(\text{remaining},\; \text{bytesToPageEnd})$$
   De este modo emite `Write Enable (0x06)` → `Quad Input Page Program (0x32)` → `AutoPolling BUSY==0` por cada segmento de página, haciendo completamente transparente al usuario escribir arreglos de cualquier tamaño y alineación.

3. **Activación no invasiva del bit `QE` (Quad Enable — SR2 bit 1)**  
   Antes de escribir `SR2`, `W25Q64_EnableQuadMode()` lee `SR2` con `0x35`. Si `QE` ya está en `1` (como ocurre en las `W25Q64JV-IQ` de fábrica, donde `SR2 = 0x02`), **no** ejecuta un ciclo de escritura no volátil innecesario sobre el registro de estado, preservando la vida útil de los bits de configuración.

4. **Protección de estado (`W25Q64_MODE_MEMORY_MAPPED`)**  
   En el STM32H7, una vez que el periférico QUADSPI entra en modo Memory-Mapped, cualquier comando Indirecto (`Erase`, `Write`, `ReadStatusReg`, `ReadJedecId`) fallará o bloqueará el periférico. Todas las APIs Indirectas verifican `pHandle->mode == W25Q64_MODE_INDIRECT` y devuelven `W25Q64_ERR_STATE` si el bus está en XIP, obligando a llamar primero a `W25Q64_AbortMemoryMapped()`.

---

## 5. Capa de Gestión y Seguridad Cortex-M7 (`Core/Storage_Manager/`)

### 5.1 ¿Por qué el `StorageManager` controla la MPU Región 1 dinámicamente?

El núcleo **ARM Cortex-M7** realiza **lecturas especulativas (*speculative fetches*)** agresivas sobre regiones de memoria marcadas como accesibles para llenar su *pipeline* y caché. Como se explicó en [02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md](./02_Configuracion_Arbol_de_Reloj_y_MPU_STM32H750.md):

- En `MPU_Config()` (`main.c`), la **Región 0** cubre los `4 GB` completos como `MPU_REGION_NO_ACCESS` (regla *background* de ST AN4838/AN4839).
- Si la ventana QSPI (`0x90000000`, 8 MB) se dejara habilitada permanentemente en la MPU mientras el periférico QUADSPI está en **modo Indirecto** (ejecutando un `Erase` o `Write`), una lectura especulativa del Cortex-M7 dispararía una transacción AHB al periférico QUADSPI en mitad de un comando, provocando un **HardFault** o corrompiendo el bus.

Por ello, `storage_manager.c` implementa la función privada `Storage_SetQspiMpuAccess(pMgr, enable)` que configura la **MPU Región 1** (`0x90000000`, `MPU_REGION_SIZE_8MB`, `FULL_ACCESS`, `INSTRUCTION_ACCESS_ENABLE`, `CACHEABLE`, `BUFFERABLE`, `TEX=0`) seguida de barreras `__DSB(); __ISB();`, aplicando estrictamente este orden de transición:

```mermaid
sequenceDiagram
    participant App as Aplicación / SelfTest
    participant SM as StorageManager
    participant MPU as Cortex-M7 MPU (Región 1)
    participant QSPI as QUADSPI + W25Q64JV

    Note over MPU: Al iniciar: Región 1 DESHABILITADA (hereda NO_ACCESS de Región 0)
    App->>SM: StorageManager_Init()
    SM->>MPU: Cerrar Región 1 (0x90000000 bloqueada)
    SM->>QSPI: W25Q64_Init() en modo Indirecto (Reset, JEDEC, UID, QE)

    Note over App,QSPI: Transición Indirecto -> XIP (Memory-Mapped)
    App->>SM: StorageManager_EnterXip()
    SM->>QSPI: 1) W25Q64_EnableMemoryMapped() (0xEB activo)
    SM->>MPU: 2) Abrir Región 1 (8 MB Cacheable/Bufferable) + DSB/ISB
    App->>QSPI: Lectura directa por puntero CPU *(0x907FF0F0)

    Note over App,QSPI: Transición XIP -> Indirecto (orden inverso obligatorio)
    App->>SM: StorageManager_ExitXip()
    SM->>MPU: 1) Cerrar Región 1 + DSB/ISB (cero especulaciones)
    SM->>QSPI: 2) W25Q64_AbortMemoryMapped() (HAL_QSPI_Abort)
    App->>QSPI: Nuevas escrituras/borrados seguros en modo Indirecto
```

### 5.2 Protocolo de validación integral (`StorageManager_RunSelfTest`)

El autodiagnóstico encapsulado en [storage_manager.c](../Core/Storage_Manager/storage_manager.c#L122-L233) valida de extremo a extremo todas las operaciones críticas del subsistema usando únicamente el último sector (`0x7FF000`):

1. **Borrado de sector 4 KB (`0x20`) + Blank Check:**
   - Borra `0x7FF000`, mide el tiempo real de borrado en milisegundos (`HAL_GetTick`) y lee 16 bytes en `0x7FF0F0` verificando que todos valgan `0xFF`.
2. **Escritura Quad multipágina (`0x32`) cruzando 2 fronteras de página:**
   - Genera un patrón determinístico de **300 bytes** (`txBuf[i] = (i * 37 + 0xA5) & 0xFF`) y lo escribe a partir de `0x7FF0F0`:
     - **Segmento 1:** `0x7FF0F0` – `0x7FF0FF` → `16 B` (termina exactamente en frontera de página)
     - **Segmento 2:** `0x7FF100` – `0x7FF1FF` → `256 B` (página completa)
     - **Segmento 3:** `0x7FF200` – `0x7FF21B` → `28 B` (total: `16 + 256 + 28 = 300 B`)
3. **Verificación Indirecta Fast Read Quad I/O (`0xEB`):**
   - Lee los 300 bytes vía FIFO del periférico QUADSPI y compara contra `txBuf` con `memcmp`.
4. **Verificación Memory-Mapped XIP (`0x907FF0F0`):**
   - Llama a `StorageManager_EnterXip()`, desreferencia directamente la memoria como un arreglo de RAM mediante `const volatile uint8_t *pXip = (const volatile uint8_t *)0x907FF0F0`, y valida los 300 bytes byte a byte (`0 errores`).
5. **Retorno limpio a modo Indirecto + comprobación JEDEC:**
   - Llama a `StorageManager_ExitXip()` y ejecuta `W25Q64_ReadJedecId()` para demostrar que el periférico QUADSPI no quedó bloqueado tras salir de XIP y responde `0xEF4017`.

---

## 6. Bitácora de Verificación en Hardware y Compilación

### 6.1 Fase 1 — Bring-Up inicial del bus QUADSPI @ 60 MHz (Verificado en silicio — commit `b5d113a`)

Prueba ejecutada sobre la placa real **FANKE FK750M1-VBT6 V1.1** vía `USART1` (`115200 8N1`):

```text
==================================================
  STM32H750 Colorimeter 2.0 - W25Q64JV QSPI Test  
==================================================
[OK]    W25Q64JV inicializada correctamente.
        JEDEC ID : 0xEF4017 (Mfg=0xEF Winbond, Type=0x40, Cap=0x17 = 8 MB)
        Unique ID: 00000000-DF62A018
        Status   : SR1=0x00 | SR2=0x02 (QE=1) | SR3=0x60
[OK]    Lectura Quad I/O @ 0x000000 (16 B):
        00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 0E 0F 
==================================================
```

**Conclusiones confirmadas en silicio:**
- El pinout trazado con multímetro (`PB6`, `PB2`, `PD11`, `PD12`, `PE2`, `PD13`) y la frecuencia de bus de **60 MHz** (`240 MHz / (3 + 1)`) con `SampleShifting = HALFCYCLE` operan sin errores de integridad de señal.
- El chip es una **Winbond W25Q64JV-IQ** genuina (`0xEF4017`) con el bit `QE` habilitado de fábrica (`SR2 = 0x02`) y `DRV1:0 = 11` (`SR3 = 0x60`, impedancia de salida configurada por fabricante).

### 6.2 Fase 2 — Refactorización Modular + Self-Test Erase/Write/XIP (Verificado en silicio)

Resultado de la compilación `Debug` (`arm-none-eabi-gcc` + CMake Ninja):

| Región de Memoria | Utilizado | Capacidad Total | Porcentaje |
| :--- | :---: | :---: | :---: |
| **`FLASH` (Interna H750)** | `63,636 B` | `128 KB` | `48.55 %` |
| **`DTCMRAM`** | `10,280 B` | `128 KB` | `7.84 %` |
| **`RAM_D1` / `RAM_D2` / `RAM_D3`** | `0 B` | `512 KB + 288 KB + 64 KB` | `0.00 %` *(libres para framebuffers LVGL/DMA)* |

- **Errores / Warnings en módulos del proyecto:** `0 errores`, `0 warnings`.

Salida real capturada por consola serial (`USART1` a `115200 8N1`) sobre la placa **FANKE FK750M1-VBT6 V1.1**:

```text
==================================================
    STM32H750 Colorimeter 2.0 Hub Started         
==================================================

[STORAGE] Inicializando Winbond W25Q64JV sobre QUADSPI...
[STORAGE] OK | JEDEC: 0xEF4017 | UID: 00000000-DF62A018 | QE=1

--- StorageManager Self-Test (Sector 0x7FF000) ---
[OK]    Erase 4 KB @ 0x7FF000 (51 ms) | Blank check 0xFF
[OK]    Write Quad 300 B @ 0x7FF0F0 (1 ms, 3 paginas)
[OK]    Read Quad Indirecto (0xEB): 300/300 bytes identicos
[OK]    Memory-Mapped XIP @ 0x907FF0F0: 0 errores de 300 B
[OK]    Retorno XIP -> Indirecto | JEDEC post-XIP: 0xEF4017
--------------------------------------------------
```

**Validaciones confirmadas en hardware:**
- **Borrado de sector 4 KB (`51 ms`):** Dentro de la especificación del datasheet Winbond `W25Q64JV` (`45 ms` típico / `400 ms` máximo), con verificación de celdas en `0xFF`.
- **Escritura multipágina Quad (`1 ms`, 3 páginas):** Segmentación automática de `300 B` cruzando dos fronteras de `256 B` (`16 B + 256 B + 28 B`) sin *page wrap-around*.
- **Lectura Indirecta (`0xEB`) y XIP (`0x907FF0F0`) a 60 MHz:** `300/300` bytes idénticos y `0 errores`, confirmando la integridad eléctrica de las 4 líneas de datos y la apertura/cierre dinámico de la **MPU Región 1** sin fallos por lecturas especulativas.
- **Recuperación post-XIP (`0xEF4017`):** Confirma que `0xFF` en los *Alternate Bytes* evitó entrar en *Continuous Read Mode* y que el periférico QUADSPI regresó limpiamente al modo Indirecto.

---

## 7. Referencia Rápida de la API Pública

### `StorageManager` (consumido por la aplicación)

| Función | Propósito |
| :--- | :--- |
| `StorageManager_Init(&hStorage, &g_boardStorageConfig)` | Cierra MPU Región 1, inicializa la W25Q64JV, imprime JEDEC/UID/QE |
| `StorageManager_EnterXip(&hStorage)` | Activa Memory-Mapped (`0xEB`) y abre MPU Región 1 (`0x90000000`, 8 MB) |
| `StorageManager_ExitXip(&hStorage)` | Cierra MPU Región 1 y aborta Memory-Mapped de forma segura |
| `StorageManager_RunSelfTest(&hStorage)` | Ejecuta la batería completa de 5 pruebas en el último sector (`0x7FF000`) |
| `StorageManager_GetFlashHandle(&hStorage)` | Devuelve puntero `const` al `W25Q64_HandleTypeDef` interno para lectura de metadatos |

### `W25Q64` (driver de bajo nivel)

| Función | Modo requerido | Propósito |
| :--- | :---: | :--- |
| `W25Q64_Init()` / `W25Q64_Reset()` | Indirecto | Reset software (`0x66`/`0x99`), verificación JEDEC, lectura UID, asegurar `QE=1` |
| `W25Q64_ReadJedecId()` / `W25Q64_ReadUniqueId()` | Indirecto | Lectura de identificadores de fábrica (`0x9F` / `0x4B`) |
| `W25Q64_ReadStatusReg()` / `W25Q64_EnableQuadMode()` | Indirecto | Consulta SR1/2/3 (`0x05`/`0x35`/`0x15`) y activación de `QE` (`0x31`) |
| `W25Q64_ReadQuad()` | Indirecto | Lectura rápida 4 líneas (`0xEB`) de longitud arbitraria |
| `W25Q64_EraseSector4K()` / `W25Q64_EraseBlock64K()` | Indirecto | Borrado de 4 KB (`0x20`) o 64 KB (`0xD8`) con *auto-polling* de `BUSY` |
| `W25Q64_WriteData()` | Indirecto | Escritura Quad (`0x32`) multipágina con segmentación automática de 256 B |
| `W25Q64_EnableMemoryMapped()` / `W25Q64_AbortMemoryMapped()` | Transición | Entrada y salida de modo XIP en `0x90000000` |
| `W25Q64_GetStatusString()` | Cualquiera | Conversión de `W25Q64_StatusTypeDef` a texto legible para consola |
