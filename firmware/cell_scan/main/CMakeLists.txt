set(nomodem ${CMAKE_CURRENT_LIST_DIR}/../nomodem)
set(scan ${nomodem}/apps/cell_scan/main)

# NoModem's scan (scan.c, the 5G one in nr_scan.c), cell search and console, unchanged
set(upstream ${scan}/scan.c ${scan}/nr_scan.c ${scan}/pss.c ${scan}/sss.c ${scan}/synth.c ${scan}/sib1.c ${scan}/nr.c
             ${nomodem}/apps/lab_shell.c)
idf_component_register(SRCS app_main.c board.cpp clock.c store.c lte20_none.c ${upstream}
                       INCLUDE_DIRS "." ${scan} ${nomodem}/apps
                       PRIV_REQUIRES esp_sdr sdr_os lte_phy esp_timer esp_driver_gpio esp_hw_support esp_app_format nvs_flash)
target_include_directories(${COMPONENT_LIB} PRIVATE ${nomodem}/components/common/lte_phy
    ${nomodem}/components/modem/lte20/include ${nomodem}/third_party/srsran/include)
set_source_files_properties(${scan}/pss.c ${scan}/sss.c ${scan}/synth.c ${scan}/nr.c PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math")
set_source_files_properties(${scan}/pss.c PROPERTIES COMPILE_DEFINITIONS CS_REF_LEN=NR_PSS_LEN)
