#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Receive only. Per port: mean and 99.9 % power (dB, relative to the empty RX2 connector) on low bands and on 2.4 GHz WiFi
import uhd,numpy as np,time
u=uhd.usrp.MultiUSRP("type=b200"); N=1<<19; FR=[98e6,155e6,222e6,433.5e6,945e6,2412e6,2437e6,2462e6]
def meas(sp,ant):
    u.set_rx_subdev_spec(uhd.usrp.SubdevSpec(sp)); u.set_rx_rate(8e6); u.set_rx_antenna(ant); u.set_rx_gain(45); st=u.get_rx_stream(uhd.usrp.StreamArgs("fc32","sc16")); o=[]
    for f in FR:
        u.set_rx_freq(uhd.types.TuneRequest(f)); time.sleep(.05); P=[]
        for _ in range(3 if f>2e9 else 1):
            c=uhd.types.StreamCMD(uhd.types.StreamMode.num_done); c.num_samps=N; c.stream_now=True; st.issue_stream_cmd(c)
            b=np.zeros((1,st.get_max_num_samps()),np.complex64); x=np.zeros(N,np.complex64); g=0; md=uhd.types.RXMetadata(); t=time.time()
            while g<N and time.time()-t<2:
                k=min(st.recv(b,md,.5),N-g); x[g:g+k]=b[0,:k]; g+=k
            P.append(np.abs(x[:g//200*200].reshape(-1,200)**2).mean(1))
        P=np.concatenate(P); o.append((10*np.log10(P.mean()),10*np.log10(np.percentile(P,99.5))))
    return np.array(o),u.get_rx_subdev_name(0)
print('MHz                 ',' '.join(f'{f/1e6:7.0f}' for f in FR))
for sp in ("A:A","A:B"):
    t,name=meas(sp,"TX/RX"); e,_=meas(sp,"RX2")
    print(sp,f'{name:8s} mean  ',' '.join(f'{v:7.1f}' for v in t[:,0]-e[:,0])); print('             peaks ',' '.join(f'{v:7.1f}' for v in t[:,1]-e[:,1]))
