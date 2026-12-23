# 10. Guía de Diseño de Pantallas en EEZ Studio — Interfaz Multi-Modo (480×320)

**Proyecto:** STM32H750 Colorimeter 2.0 (`STM32H750VBTx_Colorimeter`)  
**Rama de trabajo:** `feature/eez-multi-screen-ui`  
**Archivo editable:** `EEZ_Design/OPT4048_GUI/OPT4048_GUI.eez-project`  
**Salida generada:** `Core/UI/` (`screens.h`, `screens.c`, `ui.c`, `fonts.h`, etc.)  
**Resolución física:** `480 × 320 px` (*Landscape*, `ST7796S` IPS + `FT6336U`)

---

## 1. Reglas de Oro en EEZ Studio antes de Empezar

1. **Prefijos únicos por pantalla (`objects_t` es global):** EEZ Studio coloca todos los widgets con nombre de **todas las pantallas** dentro de una misma estructura C (`objects_t` en `Core/UI/screens.h`). Para evitar colisiones o sufijos `_1`:
   - `scr_home` → prefijo **`home_`**
   - `scr_reflective` → conserva los nombres actuales de `main` + **`ref_btn_menu`**
   - `scr_emissive` → prefijo **`em_`**
   - `scr_settings` → prefijo **`set_`**
2. **No configures *Events / Actions* complejos en EEZ Studio:** solo asigna el **`Name`** a cada widget interactivo o dinámico (los textos estáticos decorativos pueden quedar sin nombre). Toda la navegación (`loadScreen(...)`), eventos táctiles y actualización de datos se conectarán limpiamente en C dentro de `Core/App_Manager/UI_Manager/ui_manager.c`.
3. **Caracteres ASCII seguros (sin cuadros `□` en el TFT):** las fuentes personalizadas `font_abeezee_regular_10/12/18/24/28` y `montserrat_10/12` cubren ASCII estándar. Evita símbolos especiales en los textos de EEZ Studio:
   - Usa **`< MENU`** en vez de `‹ MENU`
   - Usa **`us`** en vez de `µs` (`600 us`)
   - Usa **`>`** en vez de `→`
   - Usa **`x`** en vez de `×` (`CCM 3x3`)
   - Usa **`-` / `+`** ASCII en botones
   - Evita tildes si ves que la fuente no las renderiza en la vista previa de EEZ Studio (ej. `DIAGNOSTICO`, `PRECISION`, `MEDICION`).
4. **Scroll desactivado en pantallas y tarjetas:** desmarca la bandera **`SCROLLABLE`** en todas las pantallas (`480×320`) y contenedores/tarjetas para evitar desplazamientos accidentales al tocar botones.
5. **Pantalla de arranque:** coloca **`scr_home`** como **primera página** en el árbol `Pages` de EEZ Studio para que el instrumento inicie siempre en el Menú Principal.

---

## 2. Paleta de Colores Unificada (Tema Oscuro Colorímetro 2.0)

| Elemento | Hex | Uso |
| :--- | :---: | :--- |
| Fondo de pantalla (`scr_*`) | `#0B0E14` | Fondo general `480×320` |
| Header superior (`480×28`) | `#12161F` | Barra superior con borde inferior `1 px #1E293B` |
| Tarjetas / Contenedores | `#121824` | Borde `1 px #1E293B`, radio `8–10 px` |
| Acento Reflectivo (Cian) | `#38BDF8` / `#0369A1` | Tarjeta reflectiva, slider, dropdown activo |
| Acento Emisivo (Ámbar) | `#F59E0B` / `#B45309` | Tarjeta emisiva, test LEDs ON |
| Acento Ajustes / Diagnóstico (Violeta) | `#D674D8` / `#7E22CE` | Barra de ajustes, títulos de diagnóstico |
| Estado OK / Activo (Verde) | `#34D399` / `#064E3B` | Badge `READY`, `QSPI OK`, switch ON |
| Peligro / Reset (Rojo) | `#FCA5A5` / `#B91C1C` | Botón `RESET W/K`, estado `HOLD` |
| Texto principal / secundario | `#F8FAFC` / `#94A3B8` | Títulos y subtítulos |

---

## 3. Especificación Pantalla por Pantalla

### 3.1 Pantalla 1: `scr_home` *(Menú Principal — Propuesta A)*

- **Tamaño:** `480 × 320`, fondo `#0B0E14`, `SCROLLABLE = OFF`.
- **Header (`0, 0, 480, 28`, bg `#12161F`, borde inferior `1 px #1E293B`):**
  - Título estático: `"OPT4048 COLORIMETER 2.0"` (`x=8, y=6`, `montserrat_12`, `#FFFFFF`)
  - Badge **`home_badge_ready`**: `"READY"` (`x=196, y=6`, bg `#064E3B`, texto `#34D399`, `montserrat_10`, radio `4`)
  - Etiqueta **`home_lbl_calib`**: `"CALIB: W/K OK"` (`x=345, y=7`, `montserrat_10`, `#16B1B8`)
- **Subtítulo superior (`x=10, y=35`):** `"SELECCIONA EL MODO DE MEDICION"` (`montserrat_10`, `#94A3B8`)
- **Dos tarjetas táctiles principales (usa objetos `Button` o `Container` con bandera `CLICKABLE = ON`):**

| Widget (`Name` exacto) | Tipo | Posición y Tamaño `(x, y, w, h)` | Estilo / Contenido |
| :--- | :---: | :---: | :--- |
| **`home_btn_reflective`** | `Button` / `Container` | `(10, 54, 225, 200)` | Bg `#121824`, borde `2 px #1E3A5F`, radio `10`. Contenido: badge `"LEDs ON"` (`#0C2D48` / `#38BDF8`), título `"REFLECTIVO"` (`abeezee_18` `#FFFFFF`), subtítulo `"Superficies y objetos"`, bullets (`CIE L*a*b* / Y%`, `Catalogo 3,656 Pantone`, `45:0 + CCM 3x3`) y franja inferior `"MEDIR SUPERFICIE >"` (`#0369A1`). |
| **`home_btn_emissive`** | `Button` / `Container` | `(245, 54, 225, 200)` | Bg `#17151F`, borde `2 px #4A3520`, radio `10`. Contenido: badge `"LEDs OFF"` (`#3B260B` / `#FBBF24`), título `"EMISIVO"` (`abeezee_18` `#FFFFFF`), subtítulo `"Pantallas, focos y luz"`, bullets (`Luxometro Min / Max`, `CCT (1.2k - 25k K)`, `CIE 1931 xy / sRGB`) y franja inferior `"MEDIR FUENTE DE LUZ >"` (`#B45309`). |
| **`home_btn_settings`** | `Button` / `Container` | `(10, 264, 460, 46)` | Bg `#12161F`, borde `1 px #334155`, radio `8`. Título `"AJUSTES Y DIAGNOSTICO"` (`abeezee_12` `#F1F5F9`), texto derecho `"ABRIR >"` (`#C084FC`). |
| **`home_lbl_settings_sub`** | `Label` *(dentro de `home_btn_settings`)* | `(44, 25, 320, 14)` | Texto dinámico resumen: `"Brillo 85% | Conv 200ms | CCM ON | Bus OK"` (`montserrat_10`, `#94A3B8`). |

---

### 3.2 Pantalla 2: `scr_reflective` *(Tu pantalla `main` actual)*

- **Acción mínima requerida:**
  1. Renombra la página `main` a **`scr_reflective`** (conservando **todos** los nombres de widgets existentes: `box_color_medido`, `lbl_pantone_ref_number`, `lab_l_value`, `btn_calib_w`, `btn_calib_k`, `btn_hold_live`, etc.).
  2. En `header_ctn` (`480×28`):
     - Agrega un botón compacto **`ref_btn_menu`** en **`(4, 3, 56, 22)`** (bg `#1E293B`, borde `1 px #334155`, radio `4`, texto `"< MENU"`, `montserrat_10`, `#E2E8F0`).
     - Recorre `header_lbl_title` hacia **`x = 68`** (y acorta el texto a `"REFLECTIVO"` o `"OPT4048 REF"` para que no choque con `header_badge_ready`).

---

### 3.3 Pantalla 3: `scr_emissive` *(Portada desde tu rama `firmware/emissive`)*

> [!TIP]
> **Atajo rápido en EEZ Studio:** puedes abrir tu proyecto `OPT4048_GUI.eez-project` de `NUCLEO-F303_OPT4048_V2.0` (rama `firmware/emissive`) en otra ventana de EEZ Studio o recrear los widgets clave usando el prefijo **`em_`** para evitar colisiones con `scr_reflective`.

**Widgets con nombre requeridos en `scr_emissive`:**
- **Header (`480×28`):**
  - **`em_btn_menu`** `(4, 3, 56, 22)` → `"< MENU"`
  - **`em_badge_ready`** → `"LIVE"` / `"HOLD"`
  - **`em_lbl_range`** → `"AUTO"`
  - **`em_lbl_mode`** → `"sRGB_LUM"` / `"sRGB_NORM"`
- **Tarjeta Color / sRGB (izquierda):**
  - **`em_box_color`** (swatch único grande del color medido)
  - **`em_lbl_hex`** (`"#FFFFFF"`)
  - **`em_bar_r`**, **`em_bar_g`**, **`em_bar_b`** (rango `0..255`)
  - **`em_lbl_r_val`**, **`em_lbl_g_val`**, **`em_lbl_b_val`** (`0..255`)
  - **`em_lbl_r_norm`**, **`em_lbl_g_norm`**, **`em_lbl_b_norm`** (`0.00..1.00`)
- **Tarjeta Luminosidad (`Lux` + `Min/Max`, centro superior):**
  - **`em_lbl_lux_val`** (`abeezee_24` o `28`, ej. `"1245.6"`)
  - **`em_lbl_lux_min`** (ej. `"Min: 12.4"`)
  - **`em_lbl_lux_max`** (ej. `"Max: 3590.2"`)
- **Tarjeta Temperatura de Color (`CCT`, centro inferior):**
  - **`em_lbl_cct_val`** (`abeezee_24`, ej. `"5650 K"`)
  - **`em_bar_cct`** (*Bar* con rango **`0 .. 1000`**, escala logarítmica `1200 K – 25000 K`; el degradado de 3 colores se aplica en `ui_manager.c` igual que en `firmware/emissive`!)
  - Etiquetas estáticas bajo la barra: `1200 K` | `5500 K` | `25000 K`
- **Tarjeta Diagrama CIE 1931 (derecha):**
  - **`em_ctn_cie_img`** (`147×165` con la imagen `img_cie_diagram` reutilizada)
  - **`em_cursor_cie_dot`** (`8×8` radio circular)
  - **`em_lbl_cie_x`**, **`em_lbl_cie_y`**, **`em_lbl_cie_z`**
- **Footer (`480×36`, botones inferiores):**
  - **`em_btn_srgb_mode`** + **`em_lbl_btn_mode`** (`"MODE: LUM"` / `"MODE: NORM"`)
  - **`em_btn_rst`** (`"RST MIN/MAX"`)
  - **`em_btn_hold`** + **`em_lbl_btn_hold`** (`"LIVE"` / `"HOLD"`)

---

### 3.4 Pantalla 4: `scr_settings` *(Ajustes y Diagnóstico)*

- **Tamaño:** `480 × 320`, fondo `#0B0E14`, `SCROLLABLE = OFF`.
- **Header (`0, 0, 480, 28`, bg `#12161F`, borde inferior `1 px #1E293B`):**
  - **`set_btn_menu`** `(4, 3, 56, 22)` → `"< MENU"`
  - Título estático `(68, 6)` → `"AJUSTES Y DIAGNOSTICO"` (`montserrat_12`, `#FFFFFF`)
  - **`set_badge_qspi`** `(390, 6, 54, 16)` → `"QSPI OK"` (`#064E3B` / `#34D399`)

#### Columna Izquierda — Configuración (`x = 9`, ancho `252 px`)

| Tarjeta | Widget (`Name` exacto) | Tipo | Posición relativa / Notas |
| :--- | :--- | :---: | :--- |
| **1. Brillo PWM**<br/>`(9, 37, 252, 82)` | **`set_lbl_brightness`** | `Label` | `"85%"` (esquina sup. derecha, `#38BDF8`, `abeezee_12`) |
| | **`set_slider_brightness`** | `Slider` | Rango **`15 .. 100`**, valor inicial **`85`**, indicador `#38BDF8`, altura `10 px` (pista cómoda para el dedo) |
| **2. Integración `OPT4048`**<br/>`(9, 127, 252, 84)` | **`set_lbl_conv_frame`** | `Label` | `"4 ch: 800 ms"` (badge sup. derecha, `#38BDF8`) |
| | **`set_btn_conv_minus`** | `Button` | `(8, 28, 32, 28)` → `"-"` (bg `#1E293B`) |
| | **`set_dd_conv_time`** | `Dropdown` | `(46, 28, 158, 28)` → **Options (12 líneas):** `600 us\n1 ms\n1.8 ms\n3.4 ms\n6.5 ms\n12.7 ms\n25 ms\n50 ms\n100 ms\n200 ms\n400 ms\n800 ms` · **`Selected = 9`** (`200 ms`) |
| | **`set_btn_conv_plus`** | `Button` | `(210, 28, 32, 28)` → `"+"` (bg `#1E293B`) |
| | **`set_lbl_conv_info`** | `Label` | `(8, 62, 236, 14)` → `"CONV_TIME_200_MS | Precision"` (`montserrat_10`, `#94A3B8`) |
| **3. CCM y Calibración**<br/>`(9, 219, 252, 92)` | **`set_sw_ccm`** | `Switch` | Fila superior derecha (`42×22`), estado inicial **`CHECKED`** (bg activo `#059669`) |
| | **`set_lbl_ccm_state`** | `Label` | `"ON"` / `"OFF"` junto al switch |
| | **`set_lbl_calib_state`** | `Label` | Fila inferior izq.: `"Activa: W:1 K:1 (CRC OK)"` (`montserrat_10`, `#34D399`) |
| | **`set_btn_reset_calib`** | `Button` | Fila inferior der. `(166, 52, 78, 28)` → `"RESET W/K"` (bg `#450A0A`, borde `#DC2626`, texto `#FCA5A5`) |

#### Columna Derecha — Diagnóstico Hardware (`x = 270`, ancho `201 px`)

| Tarjeta | Widget (`Name` exacto) | Tipo | Contenido dinámico en `ui_manager.c` |
| :--- | :--- | :---: | :--- |
| **4. Salud del Sistema**<br/>`(270, 37, 201, 180)` | **`set_lbl_diag_opt`** | `Label` | `"0x0821 OK"` (`#34D399`) |
| | **`set_lbl_diag_touch`** | `Label` | `"0x64 OK"` (`#34D399`) |
| | **`set_lbl_diag_qspi`** | `Label` | `"0xEF4017"` (`#34D399`) |
| | **`set_lbl_diag_i2c_err`** | `Label` | `"0"` (`#38BDF8`, contador real de errores `I2C2`) |
| | **`set_lbl_diag_heap`** | `Label` | `"19.9 / 128 KB (16%)"` (`montserrat_10`) |
| | **`set_bar_diag_heap`** | `Bar` | Rango `0 .. 100`, indicador `#38BDF8` |
| **5. Referencias W/K y Test LEDs**<br/>`(270, 225, 201, 86)` | **`set_lbl_calib_w_lux`** | `Label` | `"W: 3632 lx"` (`#38BDF8`, izquierda) |
| | **`set_lbl_calib_w_xyz`** | `Label` | `"(307.5,313.2,245.6)"` (`#94A3B8`, derecha) |
| | **`set_lbl_calib_k_lux`** | `Label` | `"K: 0.24 lx"` (`#34D399`, izquierda) |
| | **`set_lbl_calib_k_xyz`** | `Label` | `"(0.023,0.020,0.030)"` (`#94A3B8`, derecha) |
| | **`set_btn_led_test`** | `Button` | Ancho completo `(8, 52, 185, 26)` → **`set_lbl_led_test`** `"TEST LEDs 519A: OFF"` |

---

## 4. Flujo de Trabajo Cuando Termines en EEZ Studio

1. En EEZ Studio, ejecuta **Build (`Ctrl+B`)** para regenerar `Core/UI/` dentro de `D:\STM32_Projects\STM32H750VBTx_Colorimeter`.
2. **Cierra EEZ Studio** (o guárdalo) y avísame aquí — recuerda cerrar EEZ Studio antes de cambiar de rama en Git en el futuro para evitar que regenere archivos en otra rama.
3. Yo me encargo de:
   - Validar todos los IDs generados en `Core/UI/screens.h`.
   - Actualizar `Core/Color_Monitor/color_monitor.{h,c}` (persistencia `CM_CalibRecord_t` v2 en QSPI `0x7FE000` con `whiteLux`, `darkLux`, brillo, `convTime` y `ccmEnabled`, más soporte en vivo para cambiar modo Reflectivo ↔ Emisivo y `CCM 3×3` ON/OFF).
   - Conectar las 4 pantallas completas (`scr_home`, `scr_reflective`, `scr_emissive`, `scr_settings`) en `Core/App_Manager/UI_Manager/ui_manager.c` (incluyendo el degradado de 3 colores para la barra `CCT` en `scr_emissive`).
   - Compilar `App_XIP` (`-O2 -g3`) para que lo flashees directo por `COM5` con `Tools\flash_qspi.py`.
