cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME STM32-ModbusLab)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME} LANGUAGES C ASM)
message("Build type: " ${CMAKE_BUILD_TYPE})

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user sources here
    BSP/Src/delay.c
    BSP/Src/i2c_stm32_ll.c
    BSP/Src/bsp_i2c.c
    BSP/Src/oled_port.c
    BSP/Src/multi_button.c
    BSP/Src/key_port.c
    BSP/Src/oled.c
    BSP/Src/oled_data.c
    BSP/Src/at24cxx.c
    BSP/Src/at24xx_port.c
    BSP/Src/app_test.c
    BSP/Src/modbus.c
    BSP/Src/modbus_codec.c
    BSP/Src/modbus_counter.c
    BSP/Src/modbus_master.c
    BSP/Src/modbus_port.c
    BSP/Src/modbus_device.c
    BSP/Src/modbus_sched.c
    BSP/Src/modbus_router.c
    BSP/Src/modbus_stage5.c
    BSP/Src/modbus_stage6.c
    BSP/Src/modbus_rtt.c
    BSP/Src/modbus_param.c
    BSP/Src/modbus_cfg.c
    BSP/Src/modbus_wdg.c
    BSP/Src/modbus_test.c
)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined include paths
    BSP/Inc
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
)

# 板级 IIC 后端选择：SOFT（默认，GPIO 模拟） / HARD（I2C2）
# OLED 与 AT24xx 共用同一条总线，该选项同时作用于两者
set(BSP_I2C_BACKEND "SOFT" CACHE STRING "Board IIC backend: SOFT or HARD")
set_property(CACHE BSP_I2C_BACKEND PROPERTY STRINGS SOFT HARD)
if(BSP_I2C_BACKEND STREQUAL "HARD")
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE BSP_I2C_BACKEND_SOFT=0)
    message(STATUS "BSP IIC backend: HARD (I2C2, PB10/PB11)")
else()
    message(STATUS "BSP IIC backend: SOFT (GPIO bit-bang, PB10/PB11)")
endif()

# Modbus profile (default) or original standalone I2C demonstration.
# The bus channel is fixed to USART2 PA2/PA3 with an auto-direction RS485
# module; the MCU drives no DE//RE pin (PA8 and USART1 are not used).
option(BSP_MODBUS_ENABLE "Enable Modbus RTU application" ON)
option(BSP_MODBUS_MASTER_TEST "Run the scripted master test instead of the slave app" OFF)
option(BSP_MODBUS_LOOPBACK "Master test talks to a local slave (no UART/bus)" OFF)
option(BSP_MB_MULTI_SLAVE "Stage 5: one board answers 4 logical slave ids" OFF)
option(BSP_MB_SCHED_TEST "Stage 5: run the non-blocking scheduler experiment as master" OFF)
option(BSP_MB_P6_TEST "Stage 6: run the FC08/param/IWDG/RTT experiment as master" OFF)
option(BSP_MB_IWDG_ENABLE "Enable the 1.4 s IWDG on the Modbus build" ON)
set(BSP_MODBUS_BAUD "115200" CACHE STRING "USART2 baud rate (8E1)")
set(BSP_MB_STRESS_READS "10000" CACHE STRING "Master anti-tearing stress reads (2000..10000)")
option(BSP_MODBUS_SLAVE_UI "Refresh the slave OLED status page (disable for stress runs)" ON)
set(BSP_MODBUS_UNIT_ID "1" CACHE STRING "Modbus slave unit id (1..247)")
if(BSP_MODBUS_LOOPBACK AND NOT BSP_MODBUS_MASTER_TEST)
    message(FATAL_ERROR "BSP_MODBUS_LOOPBACK requires BSP_MODBUS_MASTER_TEST=ON")
endif()
if(BSP_MB_SCHED_TEST AND NOT BSP_MODBUS_MASTER_TEST)
    message(FATAL_ERROR "BSP_MB_SCHED_TEST requires BSP_MODBUS_MASTER_TEST=ON")
endif()
if(BSP_MB_P6_TEST AND NOT BSP_MODBUS_MASTER_TEST)
    message(FATAL_ERROR "BSP_MB_P6_TEST requires BSP_MODBUS_MASTER_TEST=ON")
endif()
if(BSP_MB_MULTI_SLAVE AND BSP_MODBUS_MASTER_TEST)
    message(FATAL_ERROR "BSP_MB_MULTI_SLAVE is the slave role; disable BSP_MODBUS_MASTER_TEST")
endif()
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    BSP_MODBUS_ENABLE=$<BOOL:${BSP_MODBUS_ENABLE}>
    BSP_MODBUS_MASTER_TEST=$<BOOL:${BSP_MODBUS_MASTER_TEST}>
    BSP_MODBUS_LOOPBACK=$<BOOL:${BSP_MODBUS_LOOPBACK}>
    BSP_MODBUS_BAUD=${BSP_MODBUS_BAUD}
    BSP_MB_STRESS_READS=${BSP_MB_STRESS_READS}
    BSP_MODBUS_SLAVE_UI=$<BOOL:${BSP_MODBUS_SLAVE_UI}>
    BSP_MODBUS_UNIT_ID=${BSP_MODBUS_UNIT_ID}
    BSP_MB_MULTI_SLAVE=$<BOOL:${BSP_MB_MULTI_SLAVE}>
    BSP_MB_SCHED_TEST=$<BOOL:${BSP_MB_SCHED_TEST}>
    BSP_MB_P6_TEST=$<BOOL:${BSP_MB_P6_TEST}>
    BSP_MB_IWDG_ENABLE=$<BOOL:${BSP_MB_IWDG_ENABLE}>)
message(STATUS "Modbus: enable=${BSP_MODBUS_ENABLE} master_test=${BSP_MODBUS_MASTER_TEST} loopback=${BSP_MODBUS_LOOPBACK} baud=${BSP_MODBUS_BAUD} stress=${BSP_MB_STRESS_READS} unit=${BSP_MODBUS_UNIT_ID} multi_slave=${BSP_MB_MULTI_SLAVE} sched_test=${BSP_MB_SCHED_TEST} p6_test=${BSP_MB_P6_TEST} iwdg=${BSP_MB_IWDG_ENABLE} uart=USART2 PA2/PA3 auto-dir")

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)
