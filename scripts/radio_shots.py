#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Drive the radio's keys over the host link and save screenshots.
#   radio_shots.py OUTDIR step...
# step: keys "a,b,c" pressed in turn ("moni+f1" is a chord),
#       shot:NAME (MONI+F1, saved as OUTDIR/NAME.bmp), sleep:SECONDS.
# No TX: keys only. Port: the radio's serial by-id path, or -p PATH.
import os, sys, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rtxctl
args = sys.argv[1:]
port = "/dev/serial/by-id/usb-OpenRTX_OpenRTX_MD-UV380_Plus_00000000050C-if00"
if args[:1] == ["-p"]:
    port, args = args[1], args[2:]
out = args[0]
link = rtxctl.Link(port, None)
def key(names):
    mask = 0
    for n in names.split("+"):
        mask |= rtxctl.KEYS[n]
    link.command(rtxctl.CMD_KEY, struct.pack("<IB", mask, 0))
    time.sleep(0.2)
    link.command(rtxctl.CMD_KEY, struct.pack("<IB", 0, 0))
    time.sleep(0.5)
for step in args[1:]:
    if step.startswith("shot:"):
        key("moni+f1"); time.sleep(1.5)
        names = sorted(e.name for e in rtxctl.fs_list(link, "/screens"))
        open(f"{out}/{step[5:]}.bmp", "wb").write(rtxctl.fs_read(link, "/screens/" + names[-1]))
        print(step[5:], names[-1])
    elif step.startswith("sleep:"):
        time.sleep(float(step[6:]))
    else:
        for k in step.split(","):
            key(k)
