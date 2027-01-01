#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# txrx.py WAV FREQ_MHZ DEV SECS OUT: FM-send WAV on port B, then keep listening there
import sys,argparse,wave,time,numpy as np,threading; sys.path.insert(0,"."); import sdr_test as T, uhd
f=float(sys.argv[2])*1e6; T.check_freq(f); secs=float(sys.argv[4])
x=np.load(sys.argv[1]).astype(np.complex64); b=240; p=(np.abs(x[:len(x)//b*b])**2).reshape(-1,b).mean(1); on=np.flatnonzero(p>p.max()*.05)
end=on[0]+int(float(sys.argv[3])*1000); on=on[on<end]
y=x[max(0,on[0]-20)*b:(on[-1]+20)*b]; iq=(y/np.percentile(np.abs(y),99)*.6).astype(np.complex64)
A=argparse.Namespace(device="type=b200",port="B",freq=f,gain=45.)
d=T.usrp(A); d.set_tx_rate(T.RATE); d.set_rx_rate(T.RATE)
d.set_tx_freq(uhd.types.TuneRequest(f,T.LO_OFFSET)); d.set_rx_freq(uhd.types.TuneRequest(f,T.LO_OFFSET))
d.set_tx_gain(45); d.set_rx_gain(25); d.set_tx_antenna(T.ANTENNA); d.set_rx_antenna(T.ANTENNA)
sa=uhd.usrp.StreamArgs("fc32","sc16"); tx=d.get_tx_stream(sa); m=uhd.types.TXMetadata(); c=tx.get_max_num_samps()*8
for i in range(0,len(iq),c):
    m.end_of_burst=i+c>=len(iq); tx.send(np.ascontiguousarray(iq[i:i+c].reshape(1,-1)),m)
rx=d.get_rx_stream(sa); n=int(secs*T.RATE); out=np.zeros(n,np.complex64); b=np.zeros((1,rx.get_max_num_samps()),np.complex64); md=uhd.types.RXMetadata()
s=uhd.types.StreamCMD(uhd.types.StreamMode.start_cont); s.stream_now=True; rx.issue_stream_cmd(s); k=0
while k<n:
    g=rx.recv(b,md,1.)
    if not g: print("rx",md.error_code); continue
    g=min(g,n-k); out[k:k+g]=b[0,:g]; k+=g
rx.issue_stream_cmd(uhd.types.StreamCMD(uhd.types.StreamMode.stop_cont)); np.save(sys.argv[5],out)
print("sent; peak after %.1f dBFS"%(10*np.log10((np.abs(out)**2).max()+1e-20)))
