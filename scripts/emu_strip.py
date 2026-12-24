#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Paste the shotNN.png of a directory into one strip.png.
import sys, glob
from PIL import Image
d = sys.argv[1]
ims = [Image.open(f) for f in sorted(glob.glob(d + "/shot*.png"))]
cols = 4
rows = (len(ims) + cols - 1) // cols
w, h = 170, 138
out = Image.new("RGB", (cols * w, rows * h), (80, 80, 80))
for n, im in enumerate(ims):
    out.paste(im, ((n % cols) * w, (n // cols) * h))
out.resize((out.width * 2, out.height * 2)).save(d + "/strip.png")
