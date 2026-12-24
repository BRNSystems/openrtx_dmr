/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include "core/formulas.h"
#include "core/utils.h"

static const double C_M_S = 299792458.0; ///< Speed of light, m/s.
static const double TWO_PI = 6.28318530717958647692;
static const double Z_50 = 50.0;         ///< Ohms of the power formula.
static const double S9_HF_DBM = -73.0;   ///< IARU Region 1 S9, below 30 MHz.
static const double S9_VHF_DBM = -93.0;  ///< IARU Region 1 S9, above.
static const double DB_PER_S = 6.0;      ///< dB of one S unit.
static const double RL_MAX_DB = 99.0;    ///< Return loss of a perfect match.

#define CHOICE(l, list)                  \
    {                                    \
        .label = (l),                    \
        .unit = "",                      \
        .choices = (list),               \
        .kind = FORMULA_CHOICE,          \
        .choiceCount = ARRAY_SIZE(list), \
    }
#define NUMBER(l, u, d)         \
    {                           \
        .label = (l),           \
        .unit = (u),            \
        .def = (d),             \
        .kind = FORMULA_NUMBER, \
    }

static double dbmToW(const double dbm)
{
    return pow(10.0, (dbm - 30.0) / 10.0);
}

static double wToDbm(const double w)
{
    return (10.0 * log10(w)) + 30.0;
}

static double sUnits(const double dbm, const double s9)
{
    return 9.0 + ((dbm - s9) / DB_PER_S);
}

/*
 * Power
 */

enum powerUnit { P_DBM = 0, P_DBW, P_W, P_MW, P_VRMS, P_DBUV };

static const char *const powerUnits[] = { "dBm", "dBW",   "W",
                                          "mW",  "V 50R", "dBuV 50R" };
static const struct formulaInput powerIn[] = {
    NUMBER("Value", "", 37.0),
    CHOICE("From", powerUnits),
};
static const char *const powerOut[] = { "dBm",    "dBW",       "W",
                                        "mW",     "V rms 50R", "dBuV 50R",
                                        "S (HF)", "S (VHF)" };

static int power(const double *in, double *out)
{
    double w;

    switch ((int)in[1]) {
        case P_DBM:
            w = dbmToW(in[0]);
            break;
        case P_DBW:
            w = pow(10.0, in[0] / 10.0);
            break;
        case P_W:
            w = in[0];
            break;
        case P_MW:
            w = in[0] / 1000.0;
            break;
        case P_VRMS:
            w = (in[0] * in[0]) / Z_50;
            break;
        default: {
            const double v = pow(10.0, in[0] / 20.0) * 1e-6;
            w = (v * v) / Z_50;
            break;
        }
    }
    if (!(w > 0.0))
        return -EDOM;

    const double dbm = wToDbm(w);
    const double v = sqrt(w * Z_50);
    out[0] = dbm;
    out[1] = dbm - 30.0;
    out[2] = w;
    out[3] = w * 1000.0;
    out[4] = v;
    out[5] = 20.0 * log10(v / 1e-6);
    out[6] = sUnits(dbm, S9_HF_DBM);
    out[7] = sUnits(dbm, S9_VHF_DBM);
    return 0;
}

/*
 * Mismatch, from VSWR, return loss or the reflection coefficient
 */

static const char *const vswrUnits[] = { "VSWR", "Return loss dB", "|Gamma|" };
static const struct formulaInput vswrIn[] = {
    NUMBER("Value", "", 1.5),
    CHOICE("From", vswrUnits),
};
static const char *const mismatchOut[] = { "VSWR",      "Return loss",
                                           "|Gamma|",   "Mismatch loss",
                                           "Reflected", "Delivered" };
static const char *const mismatchUnits[] = { "", "dB", "", "dB", "%", "%" };

static int mismatch(const double gamma, double *out)
{
    if (!(gamma >= 0.0) || !(gamma < 1.0))
        return -EDOM;

    const double reflected = gamma * gamma;
    out[0] = (1.0 + gamma) / (1.0 - gamma);
    out[1] = (gamma > 0.0) ? (-20.0 * log10(gamma)) : RL_MAX_DB;
    if (out[1] > RL_MAX_DB)
        out[1] = RL_MAX_DB;
    out[2] = gamma;
    out[3] = -10.0 * log10(1.0 - reflected);
    out[4] = reflected * 100.0;
    out[5] = (1.0 - reflected) * 100.0;
    return 0;
}

static int vswr(const double *in, double *out)
{
    double gamma;

    switch ((int)in[1]) {
        case 0:
            if (!(in[0] >= 1.0))
                return -EDOM;
            gamma = (in[0] - 1.0) / (in[0] + 1.0);
            break;
        case 1:
            if (!(in[0] > 0.0))
                return -EDOM;
            gamma = pow(10.0, -in[0] / 20.0);
            break;
        default:
            gamma = in[0];
            break;
    }

    return mismatch(gamma, out);
}

static const struct formulaInput fwdRefIn[] = {
    NUMBER("Forward", "W", 5.0),
    NUMBER("Reflected", "W", 0.2),
};

static int fwdRef(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] >= 0.0))
        return -EDOM;

    return mismatch(sqrt(in[1] / in[0]), out);
}

/*
 * Wavelength and antenna lengths
 */

static const struct formulaInput antennaIn[] = {
    NUMBER("Frequency", "MHz", 145.5),
    NUMBER("Velocity f.", "", 0.95),
};
static const char *const antennaOut[] = { "Wavelength", "1/2 wave", "1/4 wave",
                                          "5/8 wave", "1/4 wave" };
static const char *const antennaUnits[] = { "m", "m", "m", "m", "cm" };

static int antenna(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] > 0.0) || (in[1] > 1.0))
        return -EDOM;

    const double lambda = C_M_S / (in[0] * 1e6);
    out[0] = lambda;
    out[1] = lambda * in[1] / 2.0;
    out[2] = lambda * in[1] / 4.0;
    out[3] = lambda * in[1] * 5.0 / 8.0;
    out[4] = out[2] * 100.0;
    return 0;
}

/*
 * Free-space path loss and the level received
 */

static const struct formulaInput pathIn[] = {
    NUMBER("Frequency", "MHz", 433.0), NUMBER("Distance", "km", 10.0),
    NUMBER("TX power", "dBm", 37.0),   NUMBER("TX gain", "dBi", 2.15),
    NUMBER("RX gain", "dBi", 2.15),
};
static const char *const pathOut[] = { "Path loss", "RX level", "RX level",
                                       "S (VHF)" };
static const char *const pathUnits[] = { "dB", "dBm", "uV 50R", "" };

static int pathLoss(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] > 0.0))
        return -EDOM;

    // FSPL = 20 log10(d km) + 20 log10(f MHz) + 32.45 (ITU-R P.525)
    const double loss = (20.0 * log10(in[1])) + (20.0 * log10(in[0])) + 32.45;
    const double rx = in[2] + in[3] + in[4] - loss;
    out[0] = loss;
    out[1] = rx;
    out[2] = sqrt(dbmToW(rx) * Z_50) * 1e6;
    out[3] = sUnits(rx, S9_VHF_DBM);
    return 0;
}

/*
 * Radio horizon over a smooth earth of 4/3 radius
 */

static const struct formulaInput horizonIn[] = {
    NUMBER("Antenna 1", "m", 10.0),
    NUMBER("Antenna 2", "m", 2.0),
};
static const char *const horizonOut[] = { "Radio horizon", "Optical" };
static const char *const horizonUnits[] = { "km", "km" };

static int horizon(const double *in, double *out)
{
    if (!(in[0] >= 0.0) || !(in[1] >= 0.0))
        return -EDOM;

    const double roots = sqrt(in[0]) + sqrt(in[1]);
    out[0] = 4.12 * roots;
    out[1] = 3.57 * roots;
    return 0;
}

/*
 * LC circuits: resonance, and the part needed for a frequency
 */

static const struct formulaInput resonanceIn[] = {
    NUMBER("L", "uH", 1.0),
    NUMBER("C", "pF", 100.0),
};
static const char *const resonanceOut[] = { "Resonance", "Resonance",
                                            "Reactance" };
static const char *const resonanceUnits[] = { "MHz", "kHz", "ohm" };

static int resonance(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] > 0.0))
        return -EDOM;

    const double l = in[0] * 1e-6;
    const double hz = 1.0 / (TWO_PI * sqrt(l * in[1] * 1e-12));
    out[0] = hz / 1e6;
    out[1] = hz / 1e3;
    out[2] = TWO_PI * hz * l;
    return 0;
}

static const struct formulaInput lForFIn[] = {
    NUMBER("Frequency", "MHz", 7.1),
    NUMBER("C", "pF", 100.0),
};
static const char *const lOut[] = { "L" };
static const char *const lUnits[] = { "uH" };

static int lForF(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] > 0.0))
        return -EDOM;

    const double w = TWO_PI * in[0] * 1e6;
    out[0] = 1.0 / (w * w * in[1] * 1e-12) * 1e6;
    return 0;
}

static const struct formulaInput cForFIn[] = {
    NUMBER("Frequency", "MHz", 7.1),
    NUMBER("L", "uH", 1.0),
};
static const char *const cOut[] = { "C" };
static const char *const cUnits[] = { "pF" };

static int cForF(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] > 0.0))
        return -EDOM;

    const double w = TWO_PI * in[0] * 1e6;
    out[0] = 1.0 / (w * w * in[1] * 1e-6) * 1e12;
    return 0;
}

static const struct formulaInput reactanceIn[] = {
    NUMBER("Frequency", "MHz", 14.2),
    NUMBER("L", "uH", 1.0),
    NUMBER("C", "pF", 100.0),
};
static const char *const reactanceOut[] = { "XL", "XC" };
static const char *const ohmUnits[] = { "ohm", "ohm", "ohm", "ohm" };

static int reactance(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] >= 0.0) || !(in[2] > 0.0))
        return -EDOM;

    const double w = TWO_PI * in[0] * 1e6;
    out[0] = w * in[1] * 1e-6;
    out[1] = 1.0 / (w * in[2] * 1e-12);
    return 0;
}

/*
 * Decibels and ratios
 */

static const char *const ratioUnits[] = { "dB", "Power ratio",
                                          "Voltage ratio" };
static const struct formulaInput ratioIn[] = {
    NUMBER("Value", "", 3.0),
    CHOICE("From", ratioUnits),
};
static const char *const ratioOut[] = { "dB", "Power ratio", "Voltage ratio" };

static int ratio(const double *in, double *out)
{
    double db;

    switch ((int)in[1]) {
        case 0:
            db = in[0];
            break;
        case 1:
            if (!(in[0] > 0.0))
                return -EDOM;
            db = 10.0 * log10(in[0]);
            break;
        default:
            if (!(in[0] > 0.0))
                return -EDOM;
            db = 20.0 * log10(in[0]);
            break;
    }

    out[0] = db;
    out[1] = pow(10.0, db / 10.0);
    out[2] = pow(10.0, db / 20.0);
    return 0;
}

static const struct formulaInput addPowerIn[] = {
    NUMBER("Power 1", "dBm", 30.0),
    NUMBER("Power 2", "dBm", 30.0),
};
static const char *const addPowerOut[] = { "Sum", "Sum" };
static const char *const addPowerUnits[] = { "dBm", "W" };

static int addPower(const double *in, double *out)
{
    const double w = dbmToW(in[0]) + dbmToW(in[1]);

    out[0] = wToDbm(w);
    out[1] = w;
    return 0;
}

/*
 * Resistive attenuators, pi and T, matched at both ends
 */

static const struct formulaInput attenuatorIn[] = {
    NUMBER("Attenuation", "dB", 10.0),
    NUMBER("Impedance", "ohm", 50.0),
};
static const char *const attenuatorOut[] = { "Pi shunt", "Pi series",
                                             "T series", "T shunt" };

static int attenuator(const double *in, double *out)
{
    if (!(in[0] > 0.0) || !(in[1] > 0.0))
        return -EDOM;

    const double k = pow(10.0, in[0] / 20.0);
    const double z = in[1];
    out[0] = z * (k + 1.0) / (k - 1.0);
    out[1] = z * ((k * k) - 1.0) / (2.0 * k);
    out[2] = z * (k - 1.0) / (k + 1.0);
    out[3] = z * 2.0 * k / ((k * k) - 1.0);
    return 0;
}

/*
 * Cable loss, Ohm's law, Doppler shift
 */

static const struct formulaInput cableIn[] = {
    NUMBER("Loss", "dB/100m", 9.0),
    NUMBER("Length", "m", 15.0),
    NUMBER("Power in", "W", 5.0),
};
static const char *const cableOut[] = { "Loss", "Power out", "Power out" };
static const char *const cableUnits[] = { "dB", "W", "%" };

static int cable(const double *in, double *out)
{
    if (!(in[0] >= 0.0) || !(in[1] >= 0.0) || !(in[2] >= 0.0))
        return -EDOM;

    const double loss = in[0] * in[1] / 100.0;
    const double kept = pow(10.0, -loss / 10.0);
    out[0] = loss;
    out[1] = in[2] * kept;
    out[2] = kept * 100.0;
    return 0;
}

static const struct formulaInput ohmIn[] = {
    NUMBER("Voltage", "V", 13.8),
    NUMBER("Resistance", "ohm", 50.0),
};
static const char *const ohmOut[] = { "Current", "Power" };
static const char *const ohmOutUnits[] = { "A", "W" };

static int ohm(const double *in, double *out)
{
    if (!(in[1] > 0.0))
        return -EDOM;

    out[0] = in[0] / in[1];
    out[1] = in[0] * in[0] / in[1];
    return 0;
}

static const struct formulaInput dopplerIn[] = {
    NUMBER("Frequency", "MHz", 437.8),
    NUMBER("Speed", "m/s", 7000.0),
};
static const char *const dopplerOut[] = { "Shift", "Shift" };
static const char *const dopplerUnits[] = { "Hz", "kHz" };

static int doppler(const double *in, double *out)
{
    // Radial speed, positive when coming closer: received higher
    out[0] = in[0] * 1e6 * in[1] / C_M_S;
    out[1] = out[0] / 1e3;
    return 0;
}

/*
 * Unit conversions, base unit first
 */

static const struct formulaUnit lengthUnits[] = {
    { "m", 1.0, 0.0 },     { "km", 1000.0, 0.0 },   { "cm", 0.01, 0.0 },
    { "mm", 0.001, 0.0 },  { "in", 0.0254, 0.0 },   { "ft", 0.3048, 0.0 },
    { "yd", 0.9144, 0.0 }, { "mi", 1609.344, 0.0 }, { "nmi", 1852.0, 0.0 },
};
static const struct formulaUnit tempUnits[] = {
    { "C", 1.0, 0.0 },
    { "F", 5.0 / 9.0, -32.0 * 5.0 / 9.0 },
    { "K", 1.0, -273.15 },
};
static const struct formulaUnit speedUnits[] = {
    { "m/s", 1.0, 0.0 },     { "km/h", 1.0 / 3.6, 0.0 },
    { "mph", 0.44704, 0.0 }, { "knot", 1852.0 / 3600.0, 0.0 },
    { "ft/s", 0.3048, 0.0 },
};
static const struct formulaUnit massUnits[] = {
    { "kg", 1.0, 0.0 },
    { "g", 0.001, 0.0 },
    { "t", 1000.0, 0.0 },
    { "lb", 0.45359237, 0.0 },
    { "oz", 0.028349523125, 0.0 },
};
static const struct formulaUnit pressureUnits[] = {
    { "hPa", 100.0, 0.0 },
    { "kPa", 1000.0, 0.0 },
    { "bar", 1e5, 0.0 },
    { "atm", 101325.0, 0.0 },
    { "mmHg", 133.322387415, 0.0 },
    { "inHg", 3386.389, 0.0 },
    { "psi", 6894.757293168, 0.0 },
};
static const struct formulaUnit volumeUnits[] = {
    { "L", 1.0, 0.0 },          { "mL", 0.001, 0.0 },
    { "m3", 1000.0, 0.0 },      { "gal US", 3.785411784, 0.0 },
    { "gal UK", 4.54609, 0.0 }, { "fl oz US", 0.0295735295625, 0.0 },
};
static const struct formulaUnit energyUnits[] = {
    { "J", 1.0, 0.0 },     { "kJ", 1000.0, 0.0 }, { "Wh", 3600.0, 0.0 },
    { "kWh", 3.6e6, 0.0 }, { "cal", 4.184, 0.0 }, { "kcal", 4184.0, 0.0 },
};
static const struct formulaUnit freqUnits[] = {
    { "Hz", 1.0, 0.0 },
    { "kHz", 1e3, 0.0 },
    { "MHz", 1e6, 0.0 },
    { "GHz", 1e9, 0.0 },
};
static const struct formulaUnit angleUnits[] = {
    { "deg", 1.0, 0.0 },
    { "rad", 57.29577951308232, 0.0 },
    { "grad", 0.9, 0.0 },
    { "turn", 360.0, 0.0 },
};
static const struct formulaUnit timeUnits[] = {
    { "s", 1.0, 0.0 },       { "min", 60.0, 0.0 },      { "h", 3600.0, 0.0 },
    { "day", 86400.0, 0.0 }, { "week", 604800.0, 0.0 },
};

static const struct formulaInput unitIn[] = {
    NUMBER("Value", "", 1.0),
    { .label = "From", .unit = "", .kind = FORMULA_CHOICE },
};

// clang-format off
#define RF(n, in, out, units, fn)                                          \
    {                                                                      \
        .name = (n), .inputs = (in), .outputs = (out),                    \
        .outputUnits = (units), .compute = (fn), .group = FORMULA_RF,     \
        .inputCount = ARRAY_SIZE(in), .outputCount = ARRAY_SIZE(out),     \
    }
#define CONVERSION(n, u)                                                   \
    {                                                                      \
        .name = (n), .inputs = unitIn, .units = (u),                      \
        .group = FORMULA_UNITS, .inputCount = ARRAY_SIZE(unitIn),         \
        .outputCount = ARRAY_SIZE(u),                                     \
    }
// clang-format on

static const struct formula formulas[] = {
    RF("Power, dBm, S", powerIn, powerOut, NULL, power),
    RF("VSWR, return loss", vswrIn, mismatchOut, mismatchUnits, vswr),
    RF("Fwd/refl power", fwdRefIn, mismatchOut, mismatchUnits, fwdRef),
    RF("Antenna length", antennaIn, antennaOut, antennaUnits, antenna),
    RF("Path loss", pathIn, pathOut, pathUnits, pathLoss),
    RF("Radio horizon", horizonIn, horizonOut, horizonUnits, horizon),
    RF("LC resonance", resonanceIn, resonanceOut, resonanceUnits, resonance),
    RF("L for frequency", lForFIn, lOut, lUnits, lForF),
    RF("C for frequency", cForFIn, cOut, cUnits, cForF),
    RF("Reactance", reactanceIn, reactanceOut, ohmUnits, reactance),
    RF("dB and ratios", ratioIn, ratioOut, NULL, ratio),
    RF("Add powers", addPowerIn, addPowerOut, addPowerUnits, addPower),
    RF("Attenuator", attenuatorIn, attenuatorOut, ohmUnits, attenuator),
    RF("Cable loss", cableIn, cableOut, cableUnits, cable),
    RF("Ohm's law", ohmIn, ohmOut, ohmOutUnits, ohm),
    RF("Doppler shift", dopplerIn, dopplerOut, dopplerUnits, doppler),
    CONVERSION("Length", lengthUnits),
    CONVERSION("Temperature", tempUnits),
    CONVERSION("Speed", speedUnits),
    CONVERSION("Mass", massUnits),
    CONVERSION("Pressure", pressureUnits),
    CONVERSION("Volume", volumeUnits),
    CONVERSION("Energy", energyUnits),
    CONVERSION("Frequency", freqUnits),
    CONVERSION("Angle", angleUnits),
    CONVERSION("Time", timeUnits),
};

size_t formula_count(void)
{
    return ARRAY_SIZE(formulas);
}

const struct formula *formula_get(const size_t index)
{
    return &formulas[index];
}

size_t formula_choiceCount(const struct formula *f, const size_t input)
{
    if (f->inputs[input].kind != FORMULA_CHOICE)
        return 0;

    return (f->units != NULL) ? f->outputCount : f->inputs[input].choiceCount;
}

const char *formula_choiceName(const struct formula *f, const size_t input,
                               const size_t index)
{
    if (f->units != NULL)
        return f->units[index].name;

    return f->inputs[input].choices[index];
}

const char *formula_outputName(const struct formula *f, const size_t output)
{
    return (f->units != NULL) ? f->units[output].name : f->outputs[output];
}

const char *formula_outputUnit(const struct formula *f, const size_t output)
{
    if (f->outputUnits == NULL)
        return "";

    return f->outputUnits[output];
}

int formula_compute(const struct formula *f, const double *in, double *out)
{
    for (size_t i = 0; i < f->inputCount; i++) {
        const size_t choices = formula_choiceCount(f, i);
        if ((choices != 0) && (!(in[i] >= 0.0) || (in[i] >= choices)))
            return -EINVAL;
    }

    if (f->units == NULL)
        return f->compute(in, out);

    const struct formulaUnit *from = &f->units[(size_t)in[1]];
    const double base = (in[0] * from->factor) + from->offset;
    for (size_t i = 0; i < f->outputCount; i++)
        out[i] = (base - f->units[i].offset) / f->units[i].factor;

    return 0;
}
