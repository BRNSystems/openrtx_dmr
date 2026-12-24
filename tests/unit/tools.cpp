/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>

#include "core/calc.h"
#include "core/cipher.h"
#include "core/formulas.h"

using Catch::Approx;

static double eval(const char *expr)
{
    double v = 0;
    REQUIRE(calc_eval(expr, 0, &v) == 0);
    return v;
}

static std::string format(double v, int digits = 6)
{
    char buf[CALC_FORMAT_MAX];
    calc_format(buf, v, digits);
    return buf;
}

static std::string apply(uint8_t kind, bool decode, const char *in,
                         const char *key = "")
{
    char out[128];
    REQUIRE(cipher_apply(kind, decode, in, key, out, sizeof(out)) == 0);
    return out;
}

static const struct formula *findFormula(const char *name)
{
    for (size_t i = 0; i < formula_count(); i++) {
        if (strcmp(formula_get(i)->name, name) == 0)
            return formula_get(i);
    }
    FAIL("no formula " << name);
    return nullptr;
}

TEST_CASE("Calculator precedence and functions", "[tools][calc]")
{
    REQUIRE(eval("1+2*3") == 7);
    REQUIRE(eval("(1+2)*3") == 9);
    REQUIRE(eval("2^3^2") == 512);
    REQUIRE(eval("-2^2") == -4);
    REQUIRE(eval("2^-1") == 0.5);
    REQUIRE(eval(" 10 % 4 ") == 2);
    REQUIRE(eval("1.5e3") == 1500);
    REQUIRE(eval("2e-3") == Approx(0.002));
    REQUIRE(eval("sqrt(16)+log(1000)") == 7);
    REQUIRE(eval("sin(30)") == Approx(0.5));
    REQUIRE(eval("atan(1)") == Approx(45));
    REQUIRE(eval("2*pi") == Approx(6.283185307));
    REQUIRE(eval("ln(e)") == Approx(1));

    double v;
    REQUIRE(calc_eval("ans*2", 21, &v) == 0);
    REQUIRE(v == 42);
}

TEST_CASE("Calculator errors", "[tools][calc]")
{
    double v;
    REQUIRE(calc_eval("1+", 0, &v) == -EINVAL);
    REQUIRE(calc_eval("(1", 0, &v) == -EINVAL);
    REQUIRE(calc_eval("1)", 0, &v) == -EINVAL);
    REQUIRE(calc_eval("foo(1)", 0, &v) == -EINVAL);
    REQUIRE(calc_eval("", 0, &v) == -EINVAL);
    REQUIRE(calc_eval("1/0", 0, &v) == -EDOM);
    REQUIRE(calc_eval("sqrt(-1)", 0, &v) == -EDOM);
    REQUIRE(calc_eval("((((((((((((((((((((((((((((((((((1))))))))))))))))"
                      "))))))))))))))))))",
                      0, &v)
            == -EINVAL);
}

TEST_CASE("Number formatting", "[tools][calc]")
{
    REQUIRE(format(0) == "0");
    REQUIRE(format(42) == "42");
    REQUIRE(format(-1.5) == "-1.5");
    REQUIRE(format(0.1 + 0.2) == "0.3");
    REQUIRE(format(1.0 / 3.0) == "0.333333");
    REQUIRE(format(123456789) == "123457000");
    REQUIRE(format(123456789, 10) == "123456789");
    REQUIRE(format(0.00012345) == "0.00012345");
    REQUIRE(format(1.5e-7) == "1.5e-7");
    REQUIRE(format(2.5e12) == "2.5e12");
    REQUIRE(format(9.9999999, 3) == "10");
}

TEST_CASE("Letter ciphers", "[tools][cipher]")
{
    REQUIRE(apply(CIPHER_CAESAR, false, "Hello, World", "3") == "Khoor, Zruog");
    REQUIRE(apply(CIPHER_CAESAR, true, "Khoor, Zruog", "3") == "Hello, World");
    REQUIRE(apply(CIPHER_ROT13, false, "Why did the chicken")
            == "Jul qvq gur puvpxra");
    REQUIRE(apply(CIPHER_ATBASH, false, "abc XYZ") == "zyx CBA");
    REQUIRE(apply(CIPHER_VIGENERE, false, "ATTACK AT DAWN", "LEMON")
            == "LXFOPV EF RNHR");
    REQUIRE(apply(CIPHER_VIGENERE, true, "LXFOPV EF RNHR", "lemon")
            == "ATTACK AT DAWN");

    char out[16];
    REQUIRE(cipher_apply(CIPHER_CAESAR, false, "a", "0", out, sizeof(out))
            == -EINVAL);
    REQUIRE(cipher_apply(CIPHER_CAESAR, false, "a", "x", out, sizeof(out))
            == -EINVAL);
    REQUIRE(cipher_apply(CIPHER_VIGENERE, false, "a", "", out, sizeof(out))
            == -EINVAL);
    REQUIRE(cipher_apply(CIPHER_ATBASH, false, "abcdef", "", out, 4)
            == -ENOSPC);
    REQUIRE(strcmp(out, "zyx") == 0);
}

TEST_CASE("Text encodings", "[tools][cipher]")
{
    REQUIRE(apply(CIPHER_MORSE, false, "SOS de OK1")
            == "... --- ... / -.. . / --- -.- .----");
    REQUIRE(apply(CIPHER_MORSE, true, "... --- ... / -.. .") == "SOS DE");
    REQUIRE(apply(CIPHER_HEX, false, "Hi!") == "486921");
    REQUIRE(apply(CIPHER_HEX, true, "48 69 21") == "Hi!");
    REQUIRE(apply(CIPHER_BASE64, false, "Ma") == "TWE=");
    REQUIRE(apply(CIPHER_BASE64, false, "Man") == "TWFu");
    REQUIRE(apply(CIPHER_BASE64, false, "M") == "TQ==");
    REQUIRE(apply(CIPHER_BASE64, true, "TWFu TWE=") == "ManMa");
    REQUIRE(apply(CIPHER_BINARY, false, "A") == "01000001");
    REQUIRE(apply(CIPHER_BINARY, true, "01000001 01000010") == "AB");

    char out[16];
    REQUIRE(cipher_apply(CIPHER_MORSE, true, "..x", "", out, sizeof(out))
            == -EINVAL);
    REQUIRE(cipher_apply(CIPHER_HEX, true, "4", "", out, sizeof(out))
            == -EINVAL);
    REQUIRE(cipher_apply(CIPHER_BINARY, true, "0101", "", out, sizeof(out))
            == -EINVAL);
}

TEST_CASE("Formula table is consistent", "[tools][formulas]")
{
    for (size_t i = 0; i < formula_count(); i++) {
        const struct formula *f = formula_get(i);
        REQUIRE(f->inputCount <= FORMULA_INPUTS_MAX);
        REQUIRE(f->outputCount <= FORMULA_OUTPUTS_MAX);
        REQUIRE(f->outputCount > 0);

        // Every formula computes with its defaults
        double in[FORMULA_INPUTS_MAX];
        double out[FORMULA_OUTPUTS_MAX];
        for (size_t j = 0; j < f->inputCount; j++)
            in[j] = f->inputs[j].def;
        INFO(f->name);
        REQUIRE(formula_compute(f, in, out) == 0);
        for (size_t j = 0; j < f->outputCount; j++)
            REQUIRE(formula_outputName(f, j) != nullptr);
    }
}

TEST_CASE("RF formulas", "[tools][formulas]")
{
    double out[FORMULA_OUTPUTS_MAX];

    SECTION("Power")
    {
        const double in[] = { 37.0, 0 };
        REQUIRE(formula_compute(findFormula("Power, dBm, S"), in, out) == 0);
        REQUIRE(out[2] == Approx(5.0119).epsilon(1e-4));
        const double s9[] = { -93.0, 0 };
        formula_compute(findFormula("Power, dBm, S"), s9, out);
        REQUIRE(out[7] == Approx(9.0));
        REQUIRE(out[4] == Approx(5.0e-6).epsilon(0.01)); // 5 uV
        const double zero[] = { 0.0, 2 };
        REQUIRE(formula_compute(findFormula("Power, dBm, S"), zero, out)
                == -EDOM);
    }
    SECTION("VSWR")
    {
        const double in[] = { 2.0, 0 };
        REQUIRE(formula_compute(findFormula("VSWR, return loss"), in, out)
                == 0);
        REQUIRE(out[2] == Approx(1.0 / 3.0));
        REQUIRE(out[1] == Approx(9.542).epsilon(1e-3));
        REQUIRE(out[4] == Approx(100.0 / 9.0));
        const double bad[] = { 0.5, 0 };
        REQUIRE(formula_compute(findFormula("VSWR, return loss"), bad, out)
                == -EDOM);
    }
    SECTION("Antenna")
    {
        const double in[] = { 299.792458, 1.0 };
        REQUIRE(formula_compute(findFormula("Antenna length"), in, out) == 0);
        REQUIRE(out[0] == Approx(1.0));
        REQUIRE(out[2] == Approx(0.25));
    }
    SECTION("Path loss")
    {
        const double in[] = { 1000.0, 1.0, 0.0, 0.0, 0.0 };
        formula_compute(findFormula("Path loss"), in, out);
        REQUIRE(out[0] == Approx(92.45));
    }
    SECTION("LC")
    {
        const double in[] = { 1.0, 100.0 };
        formula_compute(findFormula("LC resonance"), in, out);
        REQUIRE(out[0] == Approx(15.9155).epsilon(1e-4));
        const double back[] = { out[0], 100.0 };
        formula_compute(findFormula("L for frequency"), back, out);
        REQUIRE(out[0] == Approx(1.0));
    }
    SECTION("Attenuator")
    {
        const double in[] = { 10.0, 50.0 };
        formula_compute(findFormula("Attenuator"), in, out);
        REQUIRE(out[0] == Approx(96.25).epsilon(1e-3));
        REQUIRE(out[1] == Approx(71.15).epsilon(1e-3));
    }
    SECTION("Add powers")
    {
        const double in[] = { 30.0, 30.0 };
        formula_compute(findFormula("Add powers"), in, out);
        REQUIRE(out[0] == Approx(33.0103));
    }
}

TEST_CASE("Unit conversions", "[tools][formulas]")
{
    double out[FORMULA_OUTPUTS_MAX];
    const struct formula *temp = findFormula("Temperature");
    const double f212[] = { 212.0, 1 };

    REQUIRE(formula_compute(temp, f212, out) == 0);
    REQUIRE(out[0] == Approx(100.0));
    REQUIRE(out[2] == Approx(373.15));
    REQUIRE(formula_choiceCount(temp, 1) == 3);
    REQUIRE(strcmp(formula_choiceName(temp, 1, 2), "K") == 0);

    const double mile[] = { 1.0, 7 };
    formula_compute(findFormula("Length"), mile, out);
    REQUIRE(out[1] == Approx(1.609344));

    const double bad[] = { 1.0, 3 };
    REQUIRE(formula_compute(temp, bad, out) == -EINVAL);
}
