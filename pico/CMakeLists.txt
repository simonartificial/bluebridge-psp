cmake_minimum_required(VERSION 3.13)

# BlueBridge Pico W firmware.
#
# Pico SDK: uses PICO_SDK_PATH if it is set, otherwise downloads the pinned
# version below. Bluepad32 is a git submodule in external/bluepad32
# (run: git submodule update --init).

set(PICO_BOARD pico_w CACHE STRING "Board type")

if (NOT DEFINED PICO_SDK_PATH AND NOT DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_FETCH_FROM_GIT ON)
    set(PICO_SDK_FETCH_FROM_GIT_TAG 2.1.1)
endif()

include(pico_sdk_import.cmake)

project(bluebridge_picow C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

set(BLUEPAD32_ROOT ${CMAKE_CURRENT_LIST_DIR}/external/bluepad32)
if (NOT EXISTS ${BLUEPAD32_ROOT}/src/components/bluepad32/CMakeLists.txt)
    message(FATAL_ERROR "Bluepad32 is missing. Run: git submodule update --init")
endif()

# Use the BTstack that ships with the Pico SDK (Bluepad32's default for Pico W).
set(BTSTACK_ROOT ${PICO_SDK_PATH}/lib/btstack)

set(BB_SOURCES
    src/main.c
    src/bb_platform.c
    src/bb_state.c
    src/bb_console.c
    src/bb_led.c
    src/bb_xbox.c
)

# Only our own files: the SDK's sources (BTstack etc.) are compiled into
# these targets too and have warnings of their own.
set_source_files_properties(${BB_SOURCES} src/bb_psp.c src/bb_rumble.c src/bb_pads.c src/bb_crash.c
    PROPERTIES COMPILE_OPTIONS "-Wall;-Werror")

# libbluepad32 includes btstack_config.h and sdkconfig.h from src/.
include_directories(src)
include_directories(${BTSTACK_ROOT}/3rd-party/bluedroid/encoder/include)
include_directories(${BTSTACK_ROOT}/3rd-party/bluedroid/decoder/include)
include_directories(${BTSTACK_ROOT}/src)

add_subdirectory(${BLUEPAD32_ROOT}/src/components/bluepad32 libbluepad32)

function(bb_add_firmware name description)
    add_executable(${name} ${BB_SOURCES})
    # The SDK otherwise reads Bluetooth data for as long as there is any. A
    # controller that sends faster than it is handled then stops all timers,
    # including the one that tells the watchdog that Bluetooth works.
    target_compile_definitions(${name} PRIVATE
        PICO_BTSTACK_CYW43_MAX_HCI_PROCESS_LOOP_COUNT=32)
    target_include_directories(${name} PRIVATE
        src
        ${CMAKE_CURRENT_LIST_DIR}/../protocol
        ${BLUEPAD32_ROOT}/src/components/bluepad32/include
    )
    target_link_libraries(${name} PUBLIC
        pico_stdlib
        pico_cyw43_arch_none
        pico_btstack_classic
        pico_btstack_cyw43
        bluepad32
    )
    # bb_xbox.c: the Xbox button of newer Xbox controllers.
    target_link_options(${name} PRIVATE
        "LINKER:--wrap=uni_hid_parser_xboxone_init_report"
        "LINKER:--wrap=uni_hid_parser_xboxone_parse_usage")
    pico_set_program_name(${name} "BlueBridge")
    pico_set_program_description(${name} "${description}")
    pico_add_extra_outputs(${name})
endfunction()

# The bridge: the Pico is the USB host and drives the PSP. USB can't be used
# for the console then, so it's on the UART (GP0 = TX, GP1 = RX).
bb_add_firmware(bluebridge-picow "Bluetooth controller to PSP bridge")
target_sources(bluebridge-picow PRIVATE src/bb_psp.c src/bb_rumble.c src/bb_pads.c src/bb_crash.c)
target_include_directories(bluebridge-picow BEFORE PRIVATE src/usbhost)  # tusb_config.h
target_compile_definitions(bluebridge-picow PRIVATE
    BB_USB_HOST=1
    PICO_PANIC_FUNCTION=bb_panic  # bb_crash.c
    PICO_DEFAULT_UART_BAUD_RATE=921600)
target_link_libraries(bluebridge-picow PUBLIC
    tinyusb_host pico_multicore pico_flash hardware_watchdog)
target_link_options(bluebridge-picow PRIVATE
    "LINKER:--wrap=hcd_port_reset" "LINKER:--wrap=hcd_port_reset_end")  # see bb_psp.c
pico_enable_stdio_usb(bluebridge-picow 0)
pico_enable_stdio_uart(bluebridge-picow 1)

# Controller test: prints the controller state over the Pico's USB serial
# port. Doesn't talk to the PSP.
bb_add_firmware(bluebridge-picow-serial "Bluetooth controller test over USB serial")
target_compile_definitions(bluebridge-picow-serial PRIVATE BB_USB_HOST=0)
pico_enable_stdio_usb(bluebridge-picow-serial 1)
pico_enable_stdio_uart(bluebridge-picow-serial 0)
