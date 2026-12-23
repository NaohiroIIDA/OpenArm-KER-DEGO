cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD seeed_xiao_rp2350)
if(NOT DEFINED ENV{PICO_SDK_PATH} AND NOT PICO_SDK_PATH)
  set(PICO_SDK_FETCH_FROM_GIT ON)
  set(PICO_SDK_FETCH_FROM_GIT_TAG 2.2.0)
endif()
include(pico_sdk_import.cmake)

project(ker_controller C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

set(KER_USB_VID 0x1209 CACHE STRING "USB VID")
set(KER_USB_PID 0x0001 CACHE STRING "USB PID（既定は pid.codes の試験用）")

# proto：上流の RS-485 基板に配線した試作（電源の見張りと入り切りがない）
# v1   ：hardware/schematic.md の基板
foreach(board proto v1)
  set(t ker_controller_${board})
  add_executable(${t} src/main.cpp src/usb_descriptors.c)
  target_include_directories(${t} PRIVATE src)
  if(board STREQUAL proto)
    target_compile_definitions(${t} PRIVATE KER_PROTO=1)
  else()
    target_compile_definitions(${t} PRIVATE KER_PROTO=0)
  endif()
  target_compile_definitions(${t} PRIVATE
    KER_USB_VID=${KER_USB_VID} KER_USB_PID=${KER_USB_PID}
    PICO_FLASH_SIZE_BYTES=2097152)  # 実物は 2 MB
  target_compile_options(${t} PRIVATE -Wall -Wextra)
  target_link_libraries(${t} pico_stdlib pico_multicore pico_flash pico_unique_id
    hardware_adc hardware_flash hardware_uart hardware_watchdog tinyusb_device tinyusb_board)
  pico_enable_stdio_uart(${t} 0)  # UART0 は RS-485 に使う
  pico_enable_stdio_usb(${t} 0)
  pico_add_extra_outputs(${t})
endforeach()
