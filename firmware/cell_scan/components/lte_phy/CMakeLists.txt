# NoModem's LTE decoders for the original ESP32: its C sources, with an FFT in C for the S3's vector unit and no worker
# on the other core. Only what the scan calls gets linked.
set(nomodem ${CMAKE_CURRENT_LIST_DIR}/../../nomodem)
set(phy ${nomodem}/components/common/lte_phy)

set(o2 crc sequence cbsegm tc_interl_lte rm_turbo ra)
set(o3 turbodecoder_gen dl_rar)
set(os lte_tables system_info vecstub turbodecoder cell_regs)
foreach(f ${o2} ${o3} ${os})
    list(APPEND srcs ${phy}/${f}.c)
endforeach()
idf_component_register(SRCS ${srcs} fft1024.c no_worker.c
                       INCLUDE_DIRS ${phy}/include
                       PRIV_INCLUDE_DIRS ${phy} ${nomodem}/third_party/srsran/include
                       REQUIRES esp_sdr sdr_os)

# As in NoModem's own CMakeLists.txt
target_compile_options(${COMPONENT_LIB} PRIVATE -fno-strict-aliasing -Wno-format
    "SHELL:-include ${nomodem}/components/common/sdr_os/include/sdr_builtins.h")
target_compile_definitions(${COMPONENT_LIB} PRIVATE _GNU_SOURCE)
foreach(f ${o2})
    set_source_files_properties(${phy}/${f}.c PROPERTIES COMPILE_OPTIONS -O2)
endforeach()
foreach(f ${o3})
    set_source_files_properties(${phy}/${f}.c PROPERTIES COMPILE_OPTIONS -O3)
endforeach()
set_source_files_properties(fft1024.c PROPERTIES COMPILE_OPTIONS "-O2;-ffast-math")
