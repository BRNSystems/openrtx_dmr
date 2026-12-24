/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FORMULAS_H
#define FORMULAS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FORMULA_INPUTS_MAX 5   ///< Inputs of a formula, at most.
#define FORMULA_OUTPUTS_MAX 10 ///< Outputs of a formula, at most.

/**
 * Groups of the Tools menu.
 */
enum formulaGroup {
    FORMULA_RF = 0, ///< RF calculations.
    FORMULA_UNITS,  ///< Unit conversions.
};

/**
 * Kinds of input.
 */
enum formulaInputKind {
    FORMULA_NUMBER = 0, ///< A number typed in.
    FORMULA_CHOICE,     ///< One of a list; the value is its index.
};

/**
 * A unit of a conversion: value in the base unit = value * factor + offset.
 */
struct formulaUnit {
    const char *name;
    double factor;
    double offset;
};

/**
 * An input of a formula.
 */
struct formulaInput {
    const char *label;          ///< Name shown.
    const char *unit;           ///< Unit shown after the value, or "".
    const char *const *choices; ///< FORMULA_CHOICE: the names.
    double def;                 ///< Starting value.
    uint8_t kind;               ///< enum formulaInputKind.
    uint8_t choiceCount;        ///< FORMULA_CHOICE: names in choices.
};

/**
 * A calculation: inputs in, outputs out. A conversion has units instead of
 * a compute function: its inputs are the value and the unit it is in, its
 * outputs the value in every unit.
 */
struct formula {
    const char *name;                  ///< Name in the menu.
    const struct formulaInput *inputs; ///< The inputs.
    const char *const *outputs;        ///< Output names; NULL: units.
    const char *const *outputUnits;    ///< Output units; NULL: none.
    const struct formulaUnit *units;   ///< Conversion units, or NULL.
    /// Compute outputs from inputs; 0, or -EDOM for inputs out of range.
    int (*compute)(const double *in, double *out);
    uint8_t group;       ///< enum formulaGroup.
    uint8_t inputCount;  ///< Inputs.
    uint8_t outputCount; ///< Outputs.
};

/**
 * @return number of formulas.
 */
size_t formula_count(void);

/**
 * @param index: below formula_count().
 * @return the formula.
 */
const struct formula *formula_get(const size_t index);

/**
 * @return the name of choice index of input input of f.
 */
const char *formula_choiceName(const struct formula *f, const size_t input,
                               const size_t index);

/**
 * @return the number of choices of an input, 0 for a number.
 */
size_t formula_choiceCount(const struct formula *f, const size_t input);

/**
 * @return the name of an output.
 */
const char *formula_outputName(const struct formula *f, const size_t output);

/**
 * @return the unit of an output, "" for none.
 */
const char *formula_outputUnit(const struct formula *f, const size_t output);

/**
 * Compute the outputs of a formula.
 *
 * @param f: the formula.
 * @param in: inputCount values; a choice's value is its index.
 * @param out: room for outputCount values.
 * @return 0, -EDOM for inputs out of range (a negative length, a zero
 * frequency), -EINVAL for a choice out of range.
 */
int formula_compute(const struct formula *f, const double *in, double *out);

#ifdef __cplusplus
}
#endif

#endif // FORMULAS_H
