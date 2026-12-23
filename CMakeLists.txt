cmake_minimum_required(VERSION 3.22)

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Selector de target: APP_INTERNAL (default) | BOOTLOADER | APP_XIP | EXTERNAL_LOADER
if(NOT DEFINED COLORIMETER_TARGET)
    set(COLORIMETER_TARGET "APP_INTERNAL")
endif()

if(COLORIMETER_TARGET STREQUAL "BOOTLOADER")
    set(CMAKE_PROJECT_NAME STM32H750_Bootloader)
elseif(COLORIMETER_TARGET STREQUAL "APP_XIP")
    set(CMAKE_PROJECT_NAME STM32H750_Colorimeter_XIP)
elseif(COLORIMETER_TARGET STREQUAL "EXTERNAL_LOADER")
    set(CMAKE_PROJECT_NAME W25Q64JV_FK750M1_STM32H750)
else()
    set(CMAKE_PROJECT_NAME STM32H750VBTx_Colorimeter)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

project(${CMAKE_PROJECT_NAME})
message(STATUS "Colorimeter Target: ${COLORIMETER_TARGET} (${CMAKE_PROJECT_NAME}, ${CMAKE_BUILD_TYPE})")

enable_language(C ASM)

# Sustituir script de enlazador segun el target sin modificar archivos generados por CubeMX
if(COLORIMETER_TARGET STREQUAL "APP_XIP")
    string(REPLACE "STM32H750xx_FLASH.ld" "XIP_App/STM32H750xx_QSPI_XIP.ld"
           CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
elseif(COLORIMETER_TARGET STREQUAL "EXTERNAL_LOADER")
    string(REPLACE "STM32H750xx_FLASH.ld" "ExternalLoader/linker_stldr.ld"
           CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -nostartfiles")
endif()

add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated HAL/CMSIS definitions and STM32_Drivers object library
add_subdirectory(cmake/stm32cubemx)

list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx
)

get_filename_component(TOOLCHAIN_BIN_DIR ${CMAKE_C_COMPILER} DIRECTORY)
find_program(CUSTOM_OBJCOPY arm-none-eabi-objcopy HINTS ${TOOLCHAIN_BIN_DIR})

# ==============================================================================
# TARGET 1: BOOTLOADER XIP @ 0x08000000 (128 KB Flash interna)
# ==============================================================================
if(COLORIMETER_TARGET STREQUAL "BOOTLOADER")
    # Reemplazar fuentes de aplicacion completas de CubeMX por el subconjunto minimo del Bootloader
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES SOURCES "")
    target_sources(${CMAKE_PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/startup_stm32h750xx.s
        ${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/boot_main.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/boot_qspi_uart.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Bootloader/boot_it.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/gpio.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/quadspi.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/usart.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/stm32h7xx_hal_msp.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/syscalls.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Src/sysmem.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/W25Q64/w25q64_qspi.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Storage_Manager/storage_manager.c
        D:/STM32_Projects/Common/UART/Src/console_uart.c
    )
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Bootloader
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/W25Q64
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/Storage_Manager
        D:/STM32_Projects/Common/UART/Inc
    )
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CUSTOM_OBJCOPY} -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.bin
        COMMAND ${CUSTOM_OBJCOPY} -O ihex $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.hex
        COMMENT "Generando Bootloader (.bin y .hex)..."
    )

# ==============================================================================
# TARGET 2: EXTERNAL LOADER (.stldr) PARA STM32CUBEPROGRAMMER (AXI SRAM 0x24000004)
# ==============================================================================
elseif(COLORIMETER_TARGET STREQUAL "EXTERNAL_LOADER")
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES SOURCES "")
    target_sources(${CMAKE_PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/ExternalLoader/Dev_Inf.c
        ${CMAKE_CURRENT_SOURCE_DIR}/ExternalLoader/Loader_Src.c
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/W25Q64/w25q64_qspi.c
    )
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/ExternalLoader
        ${CMAKE_CURRENT_SOURCE_DIR}/Core/W25Q64
    )
    add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
                ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}.stldr
        COMMENT "Generando External Loader ${CMAKE_PROJECT_NAME}.stldr..."
    )

# ==============================================================================
# TARGET 3: APLICACION XIP @ 0x90000000 (8 MB W25Q64JV)
# ==============================================================================
elseif(COLORIMETER_TARGET STREQUAL "APP_XIP")
    set(ENABLE_PRINTF_FLOAT ON)
    include(D:/STM32_Projects/stm32_helper.cmake)

    # Reemplazar Core/Src/main.c por XIP_App/main_xip.c
    get_target_property(XIP_EXE_SRCS ${CMAKE_PROJECT_NAME} SOURCES)
    list(FILTER XIP_EXE_SRCS EXCLUDE REGEX ".*/Core/Src/main\\.c$")
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES SOURCES "${XIP_EXE_SRCS}")
    target_sources(${CMAKE_PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/XIP_App/main_xip.c
    )

    # Reemplazar system_stm32h7xx.c por la version segura para XIP (no apaga PLL1 ni cambia VTOR a 0x08000000)
    get_target_property(DRV_SRCS STM32_Drivers SOURCES)
    list(FILTER DRV_SRCS EXCLUDE REGEX ".*/system_stm32h7xx\\.c$")
    set_target_properties(STM32_Drivers PROPERTIES SOURCES "${DRV_SRCS}")
    target_sources(STM32_Drivers PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/XIP_App/system_stm32h7xx_xip.c
    )

    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE APP_XIP_MODE=1)

# ==============================================================================
# TARGET 4: APLICACION STANDALONE EN FLASH INTERNA (DEFAULT Debug/Release)
# ==============================================================================
else()
    set(ENABLE_PRINTF_FLOAT ON)
    include(D:/STM32_Projects/stm32_helper.cmake)
endif()
