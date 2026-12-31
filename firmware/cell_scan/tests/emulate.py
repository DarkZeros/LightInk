# SPDX-License-Identifier: AGPL-3.0-or-later
"""Runs a sim build in QEMU: the search on synthetic cells, then a scan that has to find the recorded cell. Once with a
blank nvs and once with a watch's, whose calibrated 32 kHz clock has to give the crystal's error."""
import csv, glob, os, struct, subprocess, sys, threading, time

build = sys.argv[1]
os.chdir(build)
QEMU = sorted(glob.glob(os.path.expanduser('~/.espressif/tools/qemu-xtensa/*/qemu/bin/qemu-system-xtensa')))[-1]
NVS_OFFSET, NVS_SIZE = 0x9000, 0x4000


def make_flash(name, calibration):
    subprocess.run([sys.executable, '-m', 'esptool', '--chip', 'esp32', 'merge-bin', '-o', name, '--pad-to-size', '4MB',
                    '@flash_args'], check=True, stdout=subprocess.DEVNULL)
    if calibration is None:
        return
    # As main/settings_table.cpp: format, then id, length, data. Another record before it
    blob = bytes([1, 3, 1, 7, 60, 4]) + struct.pack('<I', calibration)
    with open('nvs.csv', 'w', newline='') as f:
        csv.writer(f).writerows([['key', 'type', 'encoding', 'value'], ['lightink', 'namespace', '', ''],
                                 ['settings', 'data', 'hex2bin', blob.hex()]])
    subprocess.run([sys.executable, '-m', 'esp_idf_nvs_partition_gen', 'generate', 'nvs.csv', 'nvs.bin', hex(NVS_SIZE)],
                   check=True, stdout=subprocess.DEVNULL)
    with open(name, 'r+b') as flash, open('nvs.bin', 'rb') as nvs:
        flash.seek(NVS_OFFSET)
        flash.write(nvs.read())


class Watch:
    def __init__(self, flash):
        self.output = bytearray()
        self.process = subprocess.Popen(
            [QEMU, '-M', 'esp32', '-m', '4M', '-icount', '3', '-nographic', '-monitor', 'none', '-serial', 'stdio', '-drive',
             f'file={flash},if=mtd,format=raw', '-global', 'driver=timer.esp32.timg,property=wdt_disable,value=true'],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=self.read, daemon=True).start()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.kill()

    def read(self):
        while byte := self.process.stdout.read(1):
            self.output.extend(byte)
            sys.stdout.buffer.write(byte)
            sys.stdout.flush()

    def wait_prompt(self, start=0, seconds=60):
        end = time.time() + seconds
        while time.time() < end and self.process.poll() is None and self.output.count(b'rst:0x') < 2:
            if b'lte> ' in self.output[start:]:
                return self.output[start:].decode(errors='replace')
            time.sleep(0.05)
        raise SystemExit('\nno prompt: stuck, reset or gone')

    def command(self, line):
        start = len(self.output)
        for c in line + '\r':
            self.process.stdin.write(c.encode())
            self.process.stdin.flush()
            time.sleep(0.01)
        return self.wait_prompt(start)


def expect(text, *parts):
    for part in parts:
        if part not in text:
            raise SystemExit(f'\nFAIL: no {part!r}')


make_flash('blank.bin', None)
with Watch('blank.bin') as watch:
    expect(watch.wait_prompt(), 'not known, searching wide')
    expect(watch.command('selftest'), ' 0 wrong', ' 0 phantoms')
    expect(watch.command('scan 2139.8 2140.2'), '"pci":418', '"prb":50,"ports":2', '"plmn":["001-01"],"tac":1',
           'crystal: +4.0', ', stored')
    expect(watch.command('scan 2119.9 2120.1'), ' 0 cells')
    expect(watch.command('xtal'), 'from a cell; +4.0')

# QEMU's 32 kHz is exact: with a true period 4 ppm shorter, the crystal it is measured with is 4 ppm fast
make_flash('watch.bin', round((1 << 19) * 1e6 / 32768 / (1 + 4e-6)))
with Watch('watch.bin') as watch:
    expect(watch.wait_prompt(), "crystal +4.00 ppm (the 32 kHz clock's)")
    expect(watch.command('scan 2139.9 2140.1'), '"pci":418', '"plmn":["001-01"]')
print('\nPASS')
