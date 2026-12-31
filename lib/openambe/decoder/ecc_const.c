// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2010 mbelib Author
 * GPG Key ID: 0xEA5EFE2C (9E7A 5527 9CDC EBF7 BF1B  D772 4F98 E863 EA5E FE2C)
 *
 * Portions were originally under the ISC license; this mbelib-neo
 * distribution is provided under GPL-2.0-or-later. See LICENSE for details.
 */

/**
 * @file
 * @brief Definitions for ECC generator matrices and tables.
 */

#include "ecc_const.h"

const int hammingGenerator[4] = {0x7f08, 0x78e4, 0x66d2, 0x55b1};

const int imbe7100x4400hammingGenerator[4] = {0x7ac8, 0x3d64, 0x1eb2, 0x7591};

const int golayGenerator[12] = {0x63a, 0x31d, 0x7b4, 0x3da, 0x1ed, 0x6cc, 0x366, 0x1b3, 0x6e3, 0x54b, 0x49f, 0x475};
