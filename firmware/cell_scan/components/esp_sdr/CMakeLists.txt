# NoModem's esp_sdr interface (its headers) on the original ESP32's radio; its own driver is for the S3 only
set(nomodem ${CMAKE_CURRENT_LIST_DIR}/../../nomodem)

if(CONFIG_CELL_SCAN_SIM_CELL)
    set(radio src/sim_radio.c)
    set(embed EMBED_FILES ${CMAKE_CURRENT_LIST_DIR}/../../tests/build/cell.iq)
else()
    set(radio src/radio.c src/tuning.c)
endif()
idf_component_register(SRCS src/esp_sdr.c ${radio}
                       INCLUDE_DIRS include ${nomodem}/components/common/esp_sdr/include
                       PRIV_INCLUDE_DIRS src
                       REQUIRES sdr_os
                       PRIV_REQUIRES esp_phy esp_wifi esp_event esp_hw_support heap soc
                       ${embed})
target_link_options(${COMPONENT_LIB} INTERFACE "-T${CMAKE_CURRENT_LIST_DIR}/capture_guard.ld")
if(NOT CONFIG_CELL_SCAN_SIM_CELL)
    target_link_options(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=chip_v7_set_chan_ana")
endif()
