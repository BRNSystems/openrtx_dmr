/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
enum { INPUT };
void gpio_setMode(int pin, int mode);
int gpio_readPin(int pin);
