/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/calc.h"
#include "core/utils.h"

#define MAX_DEPTH 32   ///< Nesting of parentheses and powers.
#define NAME_MAX_LEN 5 ///< Longest function or constant name.

static const double PI = 3.14159265358979323846;
static const double DEG = 3.14159265358979323846 / 180.0;

/**
 * A recursive descent parser over the expression.
 */
struct parser {
    const char *pos; ///< Next character.
    double ans;      ///< Value of "ans".
    int depth;       ///< Nesting reached.
    bool error;      ///< Malformed expression.
};

static double expression(struct parser *p);

static char peek(struct parser *p)
{
    while (*p->pos == ' ')
        p->pos++;

    return *p->pos;
}

static bool accept(struct parser *p, const char c)
{
    if (peek(p) != c)
        return false;

    p->pos++;
    return true;
}

static double number(struct parser *p)
{
    double value = 0.0;
    bool digits = false;

    while (isdigit((unsigned char)*p->pos)) {
        value = (value * 10.0) + (*p->pos++ - '0');
        digits = true;
    }

    if (*p->pos == '.') {
        double scale = 0.1;
        p->pos++;
        while (isdigit((unsigned char)*p->pos)) {
            value += (*p->pos++ - '0') * scale;
            scale /= 10.0;
            digits = true;
        }
    }

    if (!digits) {
        p->error = true;
        return 0.0;
    }

    // An exponent only when digits follow, so "2e" stays 2 times e
    const char *e = p->pos;
    if ((*e == 'e') || (*e == 'E')) {
        e++;
        const bool negative = (*e == '-');
        if ((*e == '-') || (*e == '+'))
            e++;
        if (isdigit((unsigned char)*e)) {
            int exponent = 0;
            while (isdigit((unsigned char)*e))
                exponent = (exponent * 10) + (*e++ - '0');
            p->pos = e;
            value *= pow(10.0, negative ? -exponent : exponent);
        }
    }

    return value;
}

static double function(const char *name, const double x, bool *found)
{
    static const struct {
        const char *name;
        double (*fn)(double);
    } plain[] = {
        { "sqrt", sqrt }, { "ln", log },   { "log", log10 },
        { "exp", exp },   { "abs", fabs },
    };

    *found = true;
    for (size_t i = 0; i < ARRAY_SIZE(plain); i++) {
        if (strcmp(name, plain[i].name) == 0)
            return plain[i].fn(x);
    }

    if (strcmp(name, "sin") == 0)
        return sin(x * DEG);
    if (strcmp(name, "cos") == 0)
        return cos(x * DEG);
    if (strcmp(name, "tan") == 0)
        return tan(x * DEG);
    if (strcmp(name, "asin") == 0)
        return asin(x) / DEG;
    if (strcmp(name, "acos") == 0)
        return acos(x) / DEG;
    if (strcmp(name, "atan") == 0)
        return atan(x) / DEG;

    *found = false;
    return 0.0;
}

/*
 * A constant, or a function applied to a parenthesised argument.
 */
static double named(struct parser *p)
{
    char name[NAME_MAX_LEN + 1];
    size_t len = 0;

    while (isalpha((unsigned char)*p->pos)) {
        if (len == NAME_MAX_LEN) {
            p->error = true;
            return 0.0;
        }
        name[len++] = (char)tolower((unsigned char)*p->pos++);
    }
    name[len] = '\0';

    if (strcmp(name, "pi") == 0)
        return PI;
    if (strcmp(name, "e") == 0)
        return exp(1.0);
    if (strcmp(name, "ans") == 0)
        return p->ans;

    if (!accept(p, '(')) {
        p->error = true;
        return 0.0;
    }
    const double x = expression(p);
    if (!accept(p, ')'))
        p->error = true;

    bool found;
    const double value = function(name, x, &found);
    if (!found)
        p->error = true;

    return value;
}

static double primary(struct parser *p)
{
    const char c = peek(p);

    if (accept(p, '(')) {
        const double value = expression(p);
        if (!accept(p, ')'))
            p->error = true;
        return value;
    }
    if (isalpha((unsigned char)c))
        return named(p);

    return number(p);
}

/*
 * Unary signs, then a power: -2^2 is -4, 2^-1 is 0.5, 2^3^2 is 512.
 */
static double unary(struct parser *p)
{
    if (++p->depth > MAX_DEPTH) {
        p->error = true;
        return 0.0;
    }

    double value;
    if (accept(p, '-')) {
        value = -unary(p);
    } else if (accept(p, '+')) {
        value = unary(p);
    } else {
        value = primary(p);
        if (accept(p, '^'))
            value = pow(value, unary(p));
    }

    p->depth--;
    return value;
}

static double term(struct parser *p)
{
    double value = unary(p);

    while (!p->error) {
        if (accept(p, '*'))
            value *= unary(p);
        else if (accept(p, '/'))
            value /= unary(p);
        else if (accept(p, '%'))
            value = fmod(value, unary(p));
        else
            break;
    }

    return value;
}

static double expression(struct parser *p)
{
    double value = term(p);

    while (!p->error) {
        if (accept(p, '+'))
            value += term(p);
        else if (accept(p, '-'))
            value -= term(p);
        else
            break;
    }

    return value;
}

int calc_eval(const char *expr, const double ans, double *result)
{
    struct parser p = { .pos = expr, .ans = ans };
    const double value = expression(&p);

    if (p.error || (peek(&p) != '\0'))
        return -EINVAL;
    if (isnan(value) || isinf(value))
        return -EDOM;

    *result = value;
    return 0;
}

/*
 * Digits of a mantissa scaled to an integer, trailing zeros dropped from
 * the fraction: "12345" with point after 2 gives "12.345".
 */
static size_t putDigits(char *out, uint64_t mantissa, const int digits,
                        int pointAfter)
{
    char raw[16];
    int n = 0;

    for (int i = 0; i < digits; i++) {
        raw[digits - 1 - i] = (char)('0' + (mantissa % 10));
        mantissa /= 10;
    }
    n = digits;
    while ((n > pointAfter) && (n > 1) && (raw[n - 1] == '0'))
        n--;

    size_t len = 0;
    if (pointAfter <= 0) {
        out[len++] = '0';
        out[len++] = '.';
        for (int i = pointAfter; i < 0; i++)
            out[len++] = '0';
        pointAfter = 0;
    }
    for (int i = 0; i < n; i++) {
        if ((i == pointAfter) && (i != 0))
            out[len++] = '.';
        out[len++] = raw[i];
    }
    for (int i = n; i < pointAfter; i++)
        out[len++] = '0';

    out[len] = '\0';
    return len;
}

void calc_format(char *buf, const double value, const int digits)
{
    if (isnan(value)) {
        strcpy(buf, "nan");
        return;
    }
    if (isinf(value)) {
        strcpy(buf, (value < 0) ? "-inf" : "inf");
        return;
    }

    size_t len = 0;
    double v = value;
    if (v < 0) {
        buf[len++] = '-';
        v = -v;
    }
    if (v == 0.0) {
        strcpy(buf + len, "0");
        return;
    }

    const int sig = (digits < 1) ? 1 : ((digits > 15) ? 15 : digits);
    int exponent = (int)floor(log10(v));
    double scaled = v / pow(10.0, exponent - sig + 1);
    uint64_t mantissa = (uint64_t)llround(scaled);

    // Rounding up to a new digit: 9.99 at 2 digits is 10
    uint64_t limit = 1;
    for (int i = 0; i < sig; i++)
        limit *= 10;
    if (mantissa >= limit) {
        mantissa /= 10;
        exponent++;
    }

    if ((exponent >= -4) && (exponent < 10)) {
        putDigits(buf + len, mantissa, sig, exponent + 1);
        return;
    }

    len += putDigits(buf + len, mantissa, sig, 1);
    snprintf(buf + len, CALC_FORMAT_MAX - len, "e%d", exponent);
}
