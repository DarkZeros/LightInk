#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# What can be tested without a watch, on a PC with ESP-IDF's export.sh sourced and qemu-xtensa installed
# (idf_tools.py install qemu-xtensa):
#   host   the FFT and the PLL arithmetic
#   sim    the real firmware in the emulator, finding a cell made on the PC. Everything but the radio and the clock
set -eu
here=$(cd "$(dirname "$0")" && pwd)
app=$(cd "$here/.." && pwd)
out=$here/build
up=$app/nomodem
enb=$up/components/tower/enb
phy=$up/components/common/lte_phy
mkdir -p "$out"

host() {
	cc -O2 -Wall -Wno-misleading-indentation -I"$app/components/esp_sdr/src" "$here/host_test.c" \
		"$app/components/lte_phy/fft1024.c" -lm -o "$out/host_test"
	"$out/host_test"
}

cell() {
	srcs="$here/make_cell.c $enb/host/host_stubs.c $phy/dl_rar.c"
	for f in frame pbch grid sib1 sib2 beacon fill; do srcs="$srcs $enb/enb_$f.c"; done
	for f in cell_regs dft_pruned vecstub sequence crc cbsegm tc_interl_lte rm_turbo ra turbodecoder turbodecoder_gen \
		lte_tables system_info mac_pdu; do srcs="$srcs $phy/$f.c"; done
	# shellcheck disable=SC2086
	cc -O2 -w -fno-strict-aliasing -D_GNU_SOURCE -DPUSCH_ARENA_BYTES=36864 \
		-include "$up/components/common/sdr_os/include/sdr_builtins.h" -I"$enb/host/stub" -I"$enb/host" -I"$enb" \
		-I"$enb/m4" -I"$phy" -I"$phy/include" -I"$up/components/common/esp_sdr/include" \
		-I"$up/components/common/sdr_os/include" -I"$up/third_party/srsran/include" $srcs -lm -o "$out/make_cell"
	"$out/make_cell" "$out/cell.iq"
}

sim() {
	[ -f "$out/cell.iq" ] || cell
	idf.py -C "$app" -B "$out/sim" -D SDKCONFIG="$out/sim/sdkconfig" \
		-D SDKCONFIG_DEFAULTS="$app/sdkconfig.defaults;$here/sdkconfig.sim" build > "$out/sim.log" 2>&1 ||
		{ tail -20 "$out/sim.log"; return 1; }
	python "$here/emulate.py" "$out/sim"
}

for what in ${*:-host sim}; do $what; done
