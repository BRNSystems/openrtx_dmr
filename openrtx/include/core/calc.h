/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CALC_H
#define CALC_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CALC_FORMAT_MAX 24 ///< Bytes calc_format() writes at most, with NUL.

/**
 * Evaluate an arithmetic expression: numbers (with '.', and 'e' exponents
 * as 1.5e3), + - * / % ^ (power, right to left), parentheses, unary minus,
 * the constants pi and e, the last result as ans, and the functions sqrt,
 * ln, log (base 10), exp, abs, sin, cos, tan, asin, acos, atan (degrees).
 * Spaces are ignored.
 *
 * @param expr: the expression, NUL terminated.
 * @param ans: the value of ans.
 * @param result: set to the value.
 * @return 0, -EINVAL for a malformed expression, -EDOM for a result that is
 * not a number or is infinite (a division by zero).
 */
int calc_eval(const char *expr, const double ans, double *result);

/**
 * Write a number with up to digits significant digits, without trailing
 * zeros: fixed point from 1e-4 to below 1e10, else scientific ("1.5e-07").
 * The firmware's printf has no floating point.
 *
 * @param buf: room for CALC_FORMAT_MAX bytes.
 * @param value: the number.
 * @param digits: significant digits, 1 to 15.
 */
void calc_format(char *buf, const double value, const int digits);

#ifdef __cplusplus
}
#endif

#endif // CALC_H
