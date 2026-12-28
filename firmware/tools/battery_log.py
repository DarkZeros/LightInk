#!/usr/bin/env python3
"""Prints the battery log of main/battery_log.cpp: battery_log.py <dump of ota_1>"""
import struct
import sys
import time

data = open(sys.argv[1], "rb").read()
for at in range(0, len(data) - 511, 512):
    magic, now, average, low, high, count = struct.unpack_from("<IIHHHH", data, at)
    if magic != 0xBA772001:
        break
    awake, = struct.unpack_from("<I", data, at + 336)  # The first records don't have it
    entries = struct.unpack_from("<%dH" % count, data, at + 16)
    print(time.strftime("%d %H:%M", time.gmtime(now)), "shown %d mV" % average, "awake raw %d/%d" % (low, high),
          "" if awake == 0xFFFFFFFF else "for %.1f s" % (awake / 1000),
          " ".join("%s%d" % ("" if e & 0x8000 else "low:", e & 0xFFF) for e in entries))
