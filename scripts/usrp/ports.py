#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Receive only: which RX connector hears strong stations (peak over the median, dB)
import uhd,numpy as np,time
u=uhd.usrp.MultiUSRP("type=b200"); FR=[98e6,104e6,222e6,433.92e6,650e6,800e6,945e6]; R=4e6; N=1<<18
print('port        '+' '.join(f'{f/1e6:>11.1f}' for f in FR))
for sp in ("A:A","A:B"):
    u.set_rx_subdev_spec(uhd.usrp.SubdevSpec(sp)); u.set_rx_rate(R)
    st=u.get_rx_stream(uhd.usrp.StreamArgs("fc32","sc16")); 
    for ant in ("TX/RX","RX2"):
        u.set_rx_antenna(ant); u.set_rx_gain(40); out=[]
        for f in FR:
            u.set_rx_freq(uhd.types.TuneRequest(f)); time.sleep(.05)
            c=uhd.types.StreamCMD(uhd.types.StreamMode.num_done); c.num_samps=N; c.stream_now=True; st.issue_stream_cmd(c)
            b=np.zeros((1,st.get_max_num_samps()),np.complex64); x=np.zeros(N,np.complex64); g=0; md=uhd.types.RXMetadata(); t=time.time()
            while g<N and time.time()-t<2:
                k=min(st.recv(b,md,0.5),N-g); x[g:g+k]=b[0,:k]; g+=k
            x=x[:g//1024*1024]; p=np.mean(np.abs(np.fft.fft(x.reshape(-1,1024)*np.hanning(1024),axis=1))**2,0); p[:6]=p[-5:]=np.median(p)
            out.append(f"{10*np.log10(np.mean(np.abs(x)**2)):6.1f}/{10*np.log10(p.max()/np.median(p)):4.1f}")
        print(f'{sp} {ant:6s}  '+' '.join(f'{o:>11s}' for o in out),flush=True)
