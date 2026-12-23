# 09. Selección de Circuitos Integrados (ICs), Alternativas y Guía de BOM — PCB Colorímetro 2.0

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Objetivo:** Consolidar la lista de circuitos integrados principales, alternativas compatibles y criterios críticos de diseño de hardware para pasar del prototipo (`FK750M1-VBT6`) a una **PCB personalizada** de grado instrumento (modo **Reflectivo CIE 45°c:0°** + modo **Emisivo**).  
**Documentos relacionados:**
- [01_Asignacion_y_Configuracion_de_Pines_STM32H750.md](./01_Asignacion_y_Configuracion_de_Pines_STM32H750.md)
- [06_Integracion_Sensor_OPT4048_I2C2_STM32H750.md](./06_Integracion_Sensor_OPT4048_I2C2_STM32H750.md)
- [08_Integracion_LVGL_v9_EEZ_Studio_y_Pantone_XIP_STM32H750.md](./08_Integracion_LVGL_v9_EEZ_Studio_y_Pantone_XIP_STM32H750.md) *(Sección 6: Hallazgo PSRR del `OPT4048`)*

---

## 1. Arquitectura de Alimentación y Bloques de la PCB

```mermaid
flowchart LR
    USB["USB-C 5V_IN<br/>(2× 5.1 kΩ CC + PTC + TVS)"] --> LDO1["LDO #1: TLV75733PDRVR<br/>3V3_DIG (MCU + QSPI + Waveshare TFT)"]
    USB --> LDO2["LDO #2: TLV75733PDRVR<br/>3V3_OPT (Exclusivo Óptico/Analógico)"]
    USB --> FB["Ferrita 600 Ω + 10 µF"] --> BOOST["Boost 5V → 15V<br/>TPS61040 (EN desde GPIO)"]

    LDO1 --> MCU["STM32H750VBT6 @ 480 MHz<br/>+ W25Q64JV + Waveshare 3.5&quot; (FPC 18p)"]
    MCU -. "PB1 (TIM3_CH4) directo a LCD_BL<br/>(SS8050 integrado en módulo)" .-> MCU
    LDO2 --> RC["Filtro RC 47 Ω + 10 µF + 100 nF"] --> OPT["OPT4048 (I2C2 PB10/PB11)<br/>+ VDDA / VREF+ del MCU"]
    BOOST --> CS["LT3092 (~38 mA DC puro)<br/>R_OUT=10 Ω, R_SET=38.3 kΩ"] --> LEDS["4× Nichia 519A 5700K R9080<br/>en serie (Vf ≈ 11.4 V)"]
```

---

## 2. Tabla Maestra de ICs y Componentes Clave (Opción Principal vs. Alternativas)

### 2.1 Procesamiento y Memoria

| Subsistema | Opción Principal | Encapsulado | Alternativas Recomendadas | Notas Técnicas / Compatibilidad |
| :--- | :--- | :---: | :--- | :--- |
| **Microcontrolador (MCU)** | **`STM32H750VBT6`** *(ST)* | `LQFP-100` | • **`STM32H743VIT6`** *(LQFP-100, **2 MB Flash interna**, pin-a-pin)*<br/>• **`STM32H723VGT6`** *(LQFP-100, 550 MHz, 1 MB Flash)*<br/>• `STM32H723ZGT6` *(LQFP-144)* | El `STM32H750VBT6` reciclado de la `FK750M1` ya corre al 100 % con Bootloader + QSPI XIP. Si más adelante quisieras eliminar XIP sin cambiar el pinout `LQFP-100`, `STM32H743VIT6` es reemplazo directo. |
| **Cristal HSE** | **`25.000 MHz`** *(±10–20 ppm, `3225`)* | `SMD 3225` | • Cualquier cristal `25 MHz` (`C_L = 12 pF` o `18 pF`) + capacitores $C_1, C_2$ calculados | Mantiene intacto el árbol de reloj (`PLLM=5, PLLN=192, PLLP=2` → `480 MHz`). |
| **Memoria QSPI NOR Flash** | **`W25Q64JVSSIQ`** / **`W25Q64JVSIQ`** *(Winbond, 8 MB)* | `SOIC-8` (208 mil) | • **`W25Q128JVSIQ`** *(16 MB, pin-a-pin; solo cambiar `FlashSize=23`)*<br/>• **`GD25Q64ESIG`** / `GD25Q64CSIG` *(GigaDevice, 8 MB)*<br/>• `MX25L6433FM2I-08G` *(Macronix, 8 MB)* | Validada a `60 MHz` en modo Quad I/O (`0xEB`) XIP + borrado/escritura `.RamFunc` en sector `0x7FE000`. |

---

### 2.2 Regulación de Alimentación (`3.3 V` Digital y `3.3 V` Óptico/Analógico)

> [!IMPORTANT]
> Con base en el hallazgo experimental documentado en [Doc 08 §6](./08_Integracion_LVGL_v9_EEZ_Studio_y_Pantone_XIP_STM32H750.md), el **`OPT4048`** **NO debe compartir el riel `3.3 V` digital** con el `STM32H750`, la Flash QSPI ni la pantalla TFT. Se utilizan **dos reguladores LDO independientes** alimentados desde `5V_IN`.

| Subsistema | Opción Principal | Encapsulado | Alternativas Recomendadas | Notas Técnicas / Compatibilidad |
| :--- | :--- | :---: | :--- | :--- |
| **LDO #1 (`3V3_DIG`)** *(MCU, QSPI, módulo TFT Waveshare + Touch)* | **`TLV75733PDRVR`** *(TI, 1 A, dropout ~0.4 V)* | `WSON-6` (2×2 mm) | • **`AP2112K-3.3TRG1`** *(Diodes Inc., 600 mA, `SOT-23-5`, más fácil de soldar a mano)*<br/>• **`XC6220B331MR-G`** *(Torex, 1 A, `SOT-25`)*<br/>• `AMS1117-3.3` *(1 A, `SOT-223`, mayor dropout ~1.1 V pero funcional desde `5 V` y mayor disipación térmica)* | Alimentando MCU + QSPI + módulo Waveshare 3.5" en `3V3_DIG`, la carga total es `~300–350 mA` ($P_D \approx 0.55\text{ W}$, muy por debajo del límite de `1 A`). Colocar buen plano de cobre y 4–6 vías térmicas en el *thermal pad* del `WSON-6` hacia `GND`. |
| **LDO #2 (`3V3_OPT`)** *(Exclusivo `OPT4048` + `VDDA`/`VREF+`)* | **`TLV75733PDRVR`** *(TI, consolida BOM, estable hasta `0 mA`)* | `WSON-6` (2×2 mm) | • **`TPS7A2033PDBVR`** *(TI, 300 mA, `SOT-23-5`, ultra bajo ruido `6.5 µV_RMS`, **PSRR 95 dB @ 1 kHz** — mejor opción si buscas PSRR extremo)*<br/>• **`LP5907MFX-3.3`** *(TI, 250 mA, `SOT-23-5`, `6.5 µV_RMS`, PSRR 82 dB)*<br/>• `RT9080-33GJ5` *(Richtek, 600 mA, `SOT-23-5`, muy económico en LCSC)* | Atar ambos pines `EN` juntos a `5V_IN` para arranque sincronizado. Añadir filtro RC **`47 Ω + 10 µF + 100 nF`** pegado al `OPT4048` (caída DC de solo `1.1 mV` a `24 µA`). |

---

### 2.3 Etapa de Iluminación Reflectiva (`5 V → 15 V` Boost + Corriente Constante de Precisión)

| Subsistema | Opción Principal | Encapsulado | Alternativas Recomendadas | Notas Técnicas / Compatibilidad |
| :--- | :--- | :---: | :--- | :--- |
| **Convertidor Boost (`5 V → 15 V`)** | **`TPS61040DBVR`** *(TI, `1 MHz`, hasta `28 V`, switch `400 mA`, pin `EN`)* | `SOT-23-5` | • **`LM27313XMF`** *(TI, `1.6 MHz`, hasta `28 V`, switch `800 mA`, pin `SHDN`)*<br/>• **`MT3608`** / **`SX1308`** *(Aerosemi/Suosemi, `1.2 MHz`, `SOT-23-6`, ultra económicos en LCSC)*<br/>• **`TLV61046ADBVR`** *(TI, `SOT-23-6`, diodo Schottky integrado + desconexión real de salida)* | Controlar el pin `EN` desde un GPIO del `STM32H750` (con *pull-down* `100 kΩ`) para apagar el Boost en **modo Emisivo** (0 ruido EMI y `0 µA` en los 4 LEDs en serie). Filtrar su entrada `5 V` con ferrita `600 Ω` + `10 µF`. |
| **Fuente de Corriente Constante (`~38 mA` DC)** | **`LT3092EST`** *(Analog Devices / Linear Tech, `0.5–200 mA`, `±1 %`, `0.001 %/V`)* *(Nota: el part number real es **LT3092**, no TL3092)* | `SOT-223` *(o `LT3092ETS8` en `TSOT-23-8`)* | • **`BCR420U` / `BCR421U`** *(Infineon, `SC-74`, económico, hasta `150–200 mA`, ligeramente mayor deriva térmica)*<br/>• **Alternativa todo-en-uno (sin `LT3092`):** **`TPS61165DBVR`** *(TI, Boost + corriente constante integrado, `V_FB = 200 mV`)* o **`AP3031KTR-G1`** *(Diodes Inc., `SOT-23-6`)* | Con `15 V` de entrada y 4× `Nichia 519A` ($V_f \approx 11.4\text{ V}$), el `LT3092` tiene `~3.6 V` de margen y disipa solo **`137 mW`**. Fórmula: $I_{\text{OUT}} = 10\,\mu\text{A} \times (R_{\text{SET}} / R_{\text{OUT}})$ → **`R_OUT = 10.0 Ω`** (`0.1 % / 1 %`) y **`R_SET = 38.3 kΩ`** (`0.1 % / 1 %`) = **`38.3 mA`**. |
| **Inductor del Boost** | **`10 µH` o `22 µH` blindado (*shielded*)** *(ej. Bourns `SRN4018-100M` / Sunlord `SWPA4018S100MT`)* | `SMD 4018` | • Würth `WE-LQS` `10 µH` (`I_sat ≥ 1 A`)<br/>• TDK `VLS4012ET-100M` (`10 µH`) | **Obligatorio que sea blindado (*shielded*)** para no radiar campo magnético hacia el `OPT4048` ni las pistas `I2C2`. |
| **Diodo Schottky del Boost** | **`B5819W`** / **`MBR0530`** *(30–40 V, 0.5–1 A)* | `SOD-123` | • **`SS14`** (`SMA`, 40 V / 1 A)<br/>• `BAT54` *(no usar: corriente muy baja)* → preferir `B5819W` / `MBR0530` | Baja caída directa ($V_F \approx 0.35\text{–}0.45\text{ V}$) y recuperación instantánea para `1–1.6 MHz`. |
| **LEDs Iluminadores (×4 en serie)** | **`Nichia NVSW519AT`** (**`519A`** `5700K R9080`, CRI $R_a \ge 90, R_9 \ge 80$) | `SMD 3535` | • `Nichia 519A 5000K R9080`<br/>• **`Seoul Semiconductor SunLike`** *(espectro solar continuo CRI > 97)* | Ya validados en cabezal 3D CIE 45°c:0° con matriz `s_ccm3x3` y repetibilidad `< 0.03 %`. |

---

### 2.4 Sensor Óptico y Subsistema HMI (Display + Touch + Backlight)

| Subsistema | Opción Principal | Encapsulado | Alternativas Recomendadas | Notas Técnicas / Compatibilidad |
| :--- | :--- | :---: | :--- | :--- |
| **Sensor Colorimétrico** | **`OPT4048DTSR`** *(Texas Instruments)* | `SOT-5X3-8` | • *Referencia espectral alternativa (requiere nuevo driver):* **`AS7341`** *(ams OSRAM, 11 canales)* | Alimentar exclusivamente desde **`3V3_OPT`** con filtro RC local (`47 Ω + 10 µF + 100 nF`). Pull-ups `I2C2` (`2.2–4.7 kΩ`) a `3V3_OPT` + resistencias serie `33–47 Ω` en `PB10/PB11`. |
| **Display TFT + Touch** | **Waveshare `3.5inch Capacitive Touch LCD`** (`ST7796S` SPI + `FT6336U` I2C) | Módulo PCB c/ FPC 18p + Header 15p | • *Solo si algún día se migra a panel LCD desnudo sin PCB Waveshare:* requiere MOSFET `AO3400A` / `SI2302DS` para LEDs del backlight | `SPI1` (`PA5/PA6/PA7`) @ `25 MHz` + `DMA1_Stream0`, `I2C1` (`PB8/PB9`) @ `0x38`. El módulo **ya integra transistor `SS8050` para el backlight** y traductor `TXS0108E`: conectar **`PB1 (TIM3_CH4)` directo a `LCD_BL`** y **`VCC` a `3V3_DIG`** (sin MOSFET externo). |
| **Conector FPC en PCB** *(Interfaz al módulo Waveshare)* | **Zócalo FPC `18 pines`, paso `0.5 mm`** *(ej. serie Molex / Hirose / XKB / JUSHUO)* | `SMD 0.5 mm` | • Header `15 pines` (GH1.25 / Dupont `2.54 mm`) | **Verificación crítica de PCB:** confirmar si el cable FFC es **Tipo A** (contactos mismo lado) o **Tipo B** (lados opuestos) y elegir el zócalo (*Bottom* vs. *Top Contact*) para que **`Pin 1 (VCC)`** no quede invertido con **`Pin 18 (GND)`**. |

---

### 2.5 Interfaz USB-C, Puente UART (`flash_qspi.py`), Depuración SWD y Protección

| Subsistema | Opción Principal | Encapsulado | Alternativas Recomendadas | Notas Técnicas / Compatibilidad |
| :--- | :--- | :---: | :--- | :--- |
| **Puente USB a UART** *(`USART1`: `PA9/PA10`)* | **`CH340C`** *(WCH, oscilador interno, sin cristal externo)* | `SOIC-16` | • **`CP2102N-A02-GQFN28`** *(Silicon Labs, QFN-28, muy robusto hasta `3 Mbps`)*<br/>• **`CH340K` / `CH340E`** *(WCH, `ESSOP-10`/`MSOP-10`, ultra compactos, sin cristal)*<br/>• `FT231XS` *(FTDI)* | Permite consola de telemetría y flasheo directo del `App_XIP` con `Tools/flash_qspi.py` por un solo cable USB-C sin adaptadores externos. *(Alimentar VCC del CH340C a `3.3 V` — `3V3_DIG` — para que `TX/RX` trabajen nativos a `3.3 V`).* |
| **Protección ESD USB** | **`USBLC6-2SC6`** *(STMicroelectronics)* | `SOT-23-6` | • **`TPD2E2U06DBZR`** *(TI)*<br/>• `SRV05-4` *(protege `D+`, `D-` y `VBUS`)* | Colocar pegado al conector USB-C sobre `D+`, `D-` y `VBUS`. |
| **Protección `5V_IN`** | **Fusible PTC `750 mA`** + **TVS `SMBJ5.0A`** | `1206` / `SMB` | • PTC `500 mA` (`1206`) + TVS `SMAJ5.0A` / `PESD5V0S1BA` | Protege el puerto USB de la PC ante cortocircuitos o picos de inserción. |
| **Conector USB-C** | **USB-C `16-pin` SMD** *(ej. `TYPE-C-31-M-12`)* | `SMD` | • Cualquier receptáculo USB-C 2.0 `16-pin` con pines `CC1/CC2` accesibles | **Obligatorio:** conectar **dos resistencias independientes de `5.1 kΩ` (`1 %`)** desde `CC1` → `GND` y `CC2` → `GND` (nunca unir `CC1` y `CC2` a una sola resistencia). |

---

## 3. Lista de Verificación de Pasivos Críticos para el `STM32H750VBT6` y la PCB

Antes de cerrar el esquemático, verifica estos puntos obligatorios del datasheet/RM del `STM32H750`:

1. **Capacitores `VCAP` del regulador interno del `STM32H750`:** `2 × 2.2 µF` cerámicos (`X7R`, baja ESR, `0603`) en los pines `VCAP` (`Pin 48` y `Pin 73` en `LQFP-100`) lo más cerca posible del chip — **sin estos capacitores el Cortex-M7 a 480 MHz no arranca**.
2. **Desacoplo `VDD` del `STM32H750`:** `1 × 100 nF` pegado a **cada** pin `VDD` + `1 × 4.7 µF` o `10 µF` de reserva; `VDDA` y `VREF+` alimentados desde **`3V3_OPT`** (o filtrados con ferrita + `1 µF` + `100 nF`).
3. **Pin `BOOT0` (`Pin 94`):** resistencia *pull-down* de `10 kΩ` a `GND` + botón opcional hacia `3V3_DIG` (para recuperación DFU/UART si alguna vez se requiere).
4. **Pin `NRST`:** capacitor `100 nF` a `GND` + botón pulsador `RESET` (necesario también para entrar en ventana `QFLH` de `800 ms` del Bootloader al actualizar `App_XIP`).
5. **Pistas QSPI (`PB2`, `PB6`, `PD11`, `PD12`, `PD13`, `PE2`):** mantenerlas cortas (`< 25–30 mm`) y de longitud similar, con resistencias serie opcionales de `22–33 Ω` si el trazado es largo, lejos de la zona del `OPT4048` y del inductor del Boost.
6. **Plano `GND` único continuo:** no cortar el plano de tierra en dos islas; separar físicamente en la PCB la **zona ruidosa** (*USB-C + Boost `15 V` + conector FPC del display + MCU/QSPI*) de la **zona silenciosa** (*LDO #2 `3V3_OPT` + filtro RC `47 Ω` + `OPT4048`*). *(Nota: en `PB1` / `LCD_BL` conviene colocar una resistencia pull-down de `100 kΩ` a `GND` para que el backlight del módulo Waveshare permanezca apagado durante el reset hasta que arranque `TIM3_CH4`).*
7. **Pines de control extra recomendados en el `STM32H750` para la PCB:**
   - **1 GPIO (`LED_BOOST_EN`)** → pin `EN` del `TPS61040` (encender los 4× `Nichia 519A` solo en modo Reflectivo y apagarlos en modo Emisivo).
   - **1 entrada ADC opcional** *(divisor resistivo desde `5V_IN`)* para monitorizar la estabilidad del voltaje USB en la pantalla de diagnóstico.
   - **Conector SWD (`SWDIO/PA13`, `SWCLK/PA14`, `NRST`, `3V3_DIG`, `GND`)** para grabar el `Bootloader` inicial con ST-LINK.
