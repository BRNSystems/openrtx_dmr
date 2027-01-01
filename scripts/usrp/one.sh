#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# one.sh TEXT: send an APRS message to the radio, decode what it answers
. "$(dirname "$0")/env.sh"
cd $S/ax; printf 'OK1TST-7>APDW16::N0CALL   :%s\n' "$1" > c.txt; gen_packets -a 100 -r 48000 -o c.wav c.txt >/dev/null; python3 - <<P
import wave,numpy as np
w=wave.open("c.wav");a=np.frombuffer(w.readframes(w.getnframes()),"<i2").astype(float);a=np.r_[np.zeros(48000),a/abs(a).max()*32000,np.zeros(4800)].astype("<i2")
o=wave.open("one.wav","wb");o.setparams((1,2,48000,0,"NONE",""));o.writeframes(a.tobytes())
P
scp -q one.wav $USRP_HOST:openrtx-usrp/
ssh -o BatchMode=yes $USRP_HOST 'cd openrtx-usrp; B210_WAIT=60 timeout 90 ./b210-run openrtx python3 txrx.py one.wav 433.5 2800 10 ackrx.npy 2>&1 | grep -v INFO | tail -1; python3 sdr_test.py fm-rx ackrx.npy ackrx.wav --rate 48000 | tail -1'; scp -q $USRP_HOST:openrtx-usrp/ackrx.wav .
ffmpeg -loglevel error -y -i ackrx.wav -ar 24000 -f s16le ackrx.raw; ./v/p0.2:0.9 ackrx.raw; python3 $D/dec.py ackrx.wav
(cd "$ROOT"; python3 scripts/rtxctl.py events) | head -2
