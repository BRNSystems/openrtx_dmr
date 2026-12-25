#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Drive the Linux emulator over the host link. Steps: KEY or KEY+KEY (a press),
# long:KEY, hold:KEY:SECS, sleep:SECS, put:/path:text (backslash-n for a
# newline), shot
# (MONI+F1, the newest /screens picture as shotNN.png), emu:<console command>
# (emu:ptt toggles PTT), cli:<rtxctl args>
# (@last = the newest recording in /rec), recget (it, into out-dir).
import struct, sys, time, os
sys.path.insert(0, sys.argv[1] + "/scripts")
import rtxctl

out = sys.argv[2]
steps = sys.argv[3:]
link = rtxctl.Link("/tmp/openrtx_hostlink", None)

def keys(names, long=False):
    mask = 0
    for n in names.split("+"):
        mask |= rtxctl.KEYS[n]
    link.command(rtxctl.CMD_KEY, struct.pack("<IB", mask, 1 if long else 0))
    time.sleep(0.2)
    link.command(rtxctl.CMD_KEY, struct.pack("<IB", 0, 0))
    time.sleep(0.3)

shot = 0
for step in steps:
    if step.startswith("put:"):
        _, remote, text = step.split(":", 2)
        data = text.replace("\\n", "\n").encode()
        rtxctl.fs_put(link, remote, data)
    elif step == "shot":
        keys("moni+f1")
        time.sleep(1.0)
        names = sorted(e.name for e in rtxctl.fs_list(link, "/screens"))
        data = rtxctl.fs_read(link, "/screens/" + names[-1])
        shot += 1
        with open(f"{out}/shot{shot:02d}.png", "wb") as f:
            f.write(rtxctl.png_bytes(rtxctl.bmp_rows(data)))
    elif step.startswith("cli:"):
        if "@last" in step:
            last = sorted(e.name for e in rtxctl.fs_list(link, "/rec"))[-1]
            step = step.replace("@last", last)
        args = rtxctl.build_parser().parse_args(step[4:].split(" "))
        args.func(link, args)
    elif step.startswith("hold:"):
        _, name, secs = step.split(":")
        mask = 0
        for n in name.split("+"):
            mask |= rtxctl.KEYS[n]
        link.command(rtxctl.CMD_KEY, struct.pack("<IB", mask, 1))
        time.sleep(float(secs))
        link.command(rtxctl.CMD_KEY, struct.pack("<IB", 0, 0))
        time.sleep(0.3)
    elif step == "recget":
        names = sorted(e.name for e in rtxctl.fs_list(link, "/rec"))
        with open(f"{out}/{names[-1]}", "wb") as f:
            f.write(rtxctl.fs_read(link, "/rec/" + names[-1]))
        print("got", names[-1])
    elif step.startswith("long:"):
        keys(step[5:], True)
    elif step.startswith("emu:"):
        # A command of the emulator's console (emu:ptt toggles PTT)
        with open("/tmp/emu_in", "w") as f:
            f.write(step[4:] + "\n")
        time.sleep(0.3)
    elif step.startswith("sleep:"):
        time.sleep(float(step[6:]))
    else:
        keys(step)
print("done", shot)
