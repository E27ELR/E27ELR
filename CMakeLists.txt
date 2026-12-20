cmake_minimum_required(VERSION 3.20)
project(cm108_ts3_ptt C)

set(TS3_SDK_DIR "" CACHE PATH "Official TeamSpeak 3 Client Plugin SDK directory")
if(NOT TS3_SDK_DIR)
    message(FATAL_ERROR "Set TS3_SDK_DIR to the official TS3 Client Plugin SDK directory")
endif()
if(NOT EXISTS "${TS3_SDK_DIR}/include/ts3plugin.h")
    message(FATAL_ERROR "Could not find ${TS3_SDK_DIR}/include/ts3plugin.h")
endif()

add_library(cm108_ts3_ptt SHARED cm108_ts3_ptt.c)
target_include_directories(cm108_ts3_ptt PRIVATE "${TS3_SDK_DIR}/include")
target_compile_definitions(cm108_ts3_ptt PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0600)
target_link_libraries(cm108_ts3_ptt PRIVATE setupapi hid)
set_target_properties(cm108_ts3_ptt PROPERTIES OUTPUT_NAME "cm108_ts3_ptt")

# Optional overrides. The source file contains the same values as editable
# defaults; these CMake cache variables make repeatable builds convenient.
set(CM108_VID "0x0D8C" CACHE STRING "C-Media vendor ID")
set(CM108_GPIO_NUMBER "3" CACHE STRING "GPIO number 1..4 (GPIO3 default)")
set(CM108_ASSERTED_HIGH "1" CACHE STRING "1 for high asserted, 0 for low asserted")
set(CM108_TARGET_CHANNEL_ID "0ULL" CACHE STRING "Required TS3 target channel ID; 0 disables PTT")
set(CM108_REPORT_ID "0" CACHE STRING "HID report ID assumption; datasheet does not specify it")
set(CM108_REPORT_BUFFER_INCLUDES_ID "1" CACHE STRING "Windows HID buffer includes leading report-ID byte")
set(PTT_TX_DELAY_MS "0" CACHE STRING "Delay before asserting PTT after speech starts (ms)")
set(PTT_HANG_MS "300" CACHE STRING "Delay before releasing PTT after speech stops (ms)")
set(PTT_WATCHDOG_MS "120000" CACHE STRING "Maximum continuous PTT time in milliseconds")

target_compile_definitions(cm108_ts3_ptt PRIVATE
    CM108_VID=${CM108_VID}
    CM108_GPIO_NUMBER=${CM108_GPIO_NUMBER}
    CM108_ASSERTED_HIGH=${CM108_ASSERTED_HIGH}
    CM108_TARGET_CHANNEL_ID=${CM108_TARGET_CHANNEL_ID}
    CM108_REPORT_ID=${CM108_REPORT_ID}
    CM108_REPORT_BUFFER_INCLUDES_ID=${CM108_REPORT_BUFFER_INCLUDES_ID}
    PTT_TX_DELAY_MS=${PTT_TX_DELAY_MS}
    PTT_HANG_MS=${PTT_HANG_MS}
    PTT_WATCHDOG_MS=${PTT_WATCHDOG_MS}
)
