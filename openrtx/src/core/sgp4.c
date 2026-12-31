/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sgp4.h"
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "core/utils.h"

/*
 * The equations of Spacetrack Report No. 3, section 6, in its order. Lengths
 * are Earth radii and times minutes until the end. The symbols of the report
 * are kept in the comments.
 */

#define PI 3.14159265358979323846
#define TWO_PI (2.0 * PI)
#define DEG_RAD (PI / 180.0)
#define MINUTES_PER_DAY 1440.0
#define DEEP_SPACE_MINUTES 225.0

// Constants of the report, section 12
#define KE 0.0743669161   ///< (Earth radii)^1.5 per minute.
#define EARTH_KM 6378.135 ///< Equatorial radius, XKMPER.
#define J2 1.082616e-3
#define J3 (-0.253881e-5)
#define J4 (-1.65597e-6)
#define K2 (0.5 * J2)
#define K4 (-0.375 * J4)
#define A30 (-J3)
#define DENSITY_TOP_KM 120.0 ///< q0, above the surface.
#define DENSITY_S_KM 78.0    ///< s, above the surface.
#define PERIGEE_HIGH_KM 156.0
#define PERIGEE_LOW_KM 98.0
#define DENSITY_S_LOW_KM 20.0
#define PERIGEE_SIMPLE_KM 220.0 ///< Below it the drag terms are truncated.

#define ROUND_ORBIT 1e-4        ///< Below it terms divided by e are left out.
#define AXIS_DECAYED 0.95f      ///< Earth radii: it has come down.
#define KEPLER_ROUNDS 10
#define KEPLER_ERROR 1e-6f
#define FIELD_MAX 16
#define YEAR_PIVOT 57 ///< Two-digit years from here are 19xx.

static double square(const double x)
{
    return x * x;
}

static double cube(const double x)
{
    return x * x * x;
}

static float squaref(const float x)
{
    return x * x;
}

/*
 * Elements
 */

static bool checksumOk(const char *line)
{
    unsigned int sum = 0;

    for (size_t i = 0; i < (TLE_LINE_CHARS - 1); i++) {
        if ((line[i] >= '0') && (line[i] <= '9'))
            sum += (unsigned int)(line[i] - '0');
        else if (line[i] == '-')
            sum++;
    }

    return (char)('0' + (sum % 10)) == line[TLE_LINE_CHARS - 1];
}

/*
 * A number in the columns first to last, counted from 1 as the format does.
 */
static bool field(const char *line, const size_t first, const size_t last,
                  double *value)
{
    char text[FIELD_MAX];
    const size_t len = last - first + 1;
    const char *end;

    memcpy(text, line + first - 1, len);
    text[len] = '\0';
    *value = utils_parseDecimal(text, &end);
    if (end == text)
        return false;

    return end[strspn(end, " ")] == '\0';
}

/*
 * A field as " 66816-4": a decimal point before the digits, then the power
 * of ten.
 */
static bool exponentField(const char *line, const size_t first, double *value)
{
    char text[FIELD_MAX];
    const char *in = line + first - 1;
    const char *end;

    snprintf(text, sizeof(text), "%c.%.5se%.2s", (in[0] == '-') ? '-' : '+',
             in + 1, in + 6);
    *value = utils_parseDecimal(text, &end);
    return *end == '\0';
}

static double daysOfYear(const int year)
{
    // Days from 2000-01-01 to the first of January
    const int y = year - 1;
    const int days = (year * 365) + (y / 4) - (y / 100) + (y / 400);
    const int base = (2000 * 365) + (1999 / 4) - (1999 / 100) + (1999 / 400);

    return days - base;
}

int tle_parse(const char *line1, const char *line2, struct tle *tle)
{
    double year;
    double day;
    double number;

    if ((strnlen(line1, TLE_LINE_CHARS) < TLE_LINE_CHARS)
        || (strnlen(line2, TLE_LINE_CHARS) < TLE_LINE_CHARS)
        || (line1[0] != '1') || (line2[0] != '2')
        || (memcmp(line1 + 2, line2 + 2, 5) != 0) || !checksumOk(line1)
        || !checksumOk(line2))
        return -EINVAL;

    if (!field(line1, 19, 20, &year) || !field(line1, 21, 32, &day)
        || !exponentField(line1, 54, &tle->bstar)
        || !field(line2, 9, 16, &tle->inclination)
        || !field(line2, 18, 25, &tle->node)
        || !field(line2, 27, 33, &tle->eccentricity)
        || !field(line2, 35, 42, &tle->perigee)
        || !field(line2, 44, 51, &tle->anomaly)
        || !field(line2, 53, 63, &tle->motion))
        return -EINVAL;

    tle->epoch = daysOfYear((int)year + ((year < YEAR_PIVOT) ? 2000 : 1900))
               + day - 1.0;
    tle->inclination *= DEG_RAD;
    tle->node *= DEG_RAD;
    tle->eccentricity *= 1e-7;
    tle->perigee *= DEG_RAD;
    tle->anomaly *= DEG_RAD;
    tle->motion *= TWO_PI / MINUTES_PER_DAY;
    tle->number = field(line1, 3, 7, &number) ? (uint32_t)number : 0;
    snprintf(tle->name, sizeof(tle->name), "%.5s", line1 + 2);
    return 0;
}

void tle_setName(struct tle *tle, const char *title)
{
    if (strncmp(title, "0 ", 2) == 0)
        title += 2;

    snprintf(tle->name, sizeof(tle->name), "%.*s", TLE_NAME_SIZE - 1, title);
    size_t len = strlen(tle->name);
    while ((len > 0) && (tle->name[len - 1] == ' '))
        tle->name[--len] = '\0';
}

/*
 * Model
 */

/*
 * The density parameters: s in Earth radii from the centre, and (q0 - s)^4.
 */
static void density(const double perigeeKm, double *s, double *qs4)
{
    double height = DENSITY_S_KM;

    if (perigeeKm < PERIGEE_LOW_KM)
        height = DENSITY_S_LOW_KM;
    else if (perigeeKm < PERIGEE_HIGH_KM)
        height = perigeeKm - DENSITY_S_KM;

    *s = 1.0 + (height / EARTH_KM);
    *qs4 = square(square((DENSITY_TOP_KM - height) / EARTH_KM));
}

/*
 * The secular rates of gravity: M, omega and Omega with the suffix DF.
 */
static void gravityRates(struct sgp4 *o, const double a, const double n,
                         const double th, const double beta2)
{
    const double th2 = square(th);
    const double th4 = square(th2);
    const double p2 = square(a * beta2);
    const double first = 1.5 * K2 / p2;
    const double second = 3.0 * square(K2) / square(p2);
    const double fourth = 1.25 * K4 / square(p2);

    o->anomalyRate =
        n
        * (1.0
           + (sqrt(beta2)
              * ((first * ((3.0 * th2) - 1.0))
                 + (second * (13.0 - (78.0 * th2) + (137.0 * th4)) / 16.0))));
    o->perigeeRate = n
                   * ((-first * (1.0 - (5.0 * th2)))
                      + (second * (7.0 - (114.0 * th2) + (395.0 * th4)) / 16.0)
                      + (fourth * (3.0 - (36.0 * th2) + (49.0 * th4))));
    o->nodeRate = n * th
                * ((-2.0 * first) + (second * (4.0 - (19.0 * th2)) / 2.0)
                   + (2.0 * fourth * (3.0 - (7.0 * th2))));
}

/*
 * The terms of drag, from the coefficients C1 to C5 and D2 to D4.
 */
static void dragTerms(struct sgp4 *o, const struct tle *tle, const double a,
                      const double n, const double perigeeKm)
{
    const double e0 = tle->eccentricity;
    const double beta2 = 1.0 - square(e0);
    const double th = cos(tle->inclination);
    const double th2 = square(th);
    double s;
    double qs4;

    density(perigeeKm, &s, &qs4);

    const double xi = 1.0 / (a - s);
    const double eta = a * e0 * xi;
    const double eta2 = square(eta);
    const double psi2 = 1.0 - eta2;
    const double coef = qs4 * square(square(xi));
    const double coef1 = coef / (cube(psi2) * sqrt(psi2));
    const double c2 = coef1 * n
                    * ((a * (1.0 + (1.5 * eta2) + (e0 * eta * (4.0 + eta2))))
                       + ((1.5 * K2 * xi / psi2) * ((1.5 * th2) - 0.5)
                          * (8.0 + (24.0 * eta2) + (3.0 * square(eta2)))));
    const double wave =
        (3.0 * (1.0 - (3.0 * th2))
         * (1.0 + (1.5 * eta2) - (e0 * eta * (2.0 + (0.5 * eta2)))))
        + (0.75 * (1.0 - th2) * ((2.0 * eta2) - (e0 * eta * (1.0 + eta2)))
           * cos(2.0 * tle->perigee));
    const double c4 = 2.0 * n * coef1 * a * beta2
                    * ((eta * (2.0 + (0.5 * eta2)))
                       + (e0 * (0.5 + (2.0 * eta2)))
                       - (2.0 * K2 * xi * wave / (a * psi2)));
    const double c1 = tle->bstar * c2;
    const double c1sq = square(c1);

    o->eta = (float)eta;
    o->eccDrag = tle->bstar * c4;
    o->nodeDrag = -10.5 * n * K2 * th * c1 / (square(a) * beta2);
    o->axisDrag[0] = c1;
    o->lonDrag[0] = 1.5 * c1 * n;

    // A low perigee: the rest stays 0, dropped
    if (perigeeKm < PERIGEE_SIMPLE_KM)
        return;

    const double d2 = 4.0 * a * xi * c1sq;
    const double d3 = d2 * xi * c1 * ((17.0 * a) + s) / 3.0;
    const double d4 = d2 * square(xi) * c1sq * ((221.0 * a) + (31.0 * s)) / 6.0;
    o->axisDrag[1] = d2;
    o->axisDrag[2] = d3;
    o->axisDrag[3] = d4;
    o->lonDrag[1] = n * (d2 + (2.0 * c1sq));
    o->lonDrag[2] = n * 0.25
                  * ((3.0 * d3) + (c1 * ((12.0 * d2) + (10.0 * c1sq))));
    o->lonDrag[3] = n * 0.2
                  * ((3.0 * d4) + (12.0 * c1 * d3) + (6.0 * square(d2))
                     + (15.0 * c1sq * ((2.0 * d2) + c1sq)));
    o->eccWave =
        (float)(tle->bstar * 2.0 * coef1 * a * beta2
                * (1.0 + (2.75 * (eta2 + (eta * e0))) + (e0 * eta * eta2)));

    if (e0 > ROUND_ORBIT) {
        const double c3 = coef * xi * A30 * n * sin(tle->inclination)
                        / (K2 * e0);
        o->perigeeDrag = (float)(tle->bstar * c3 * cos(tle->perigee));
        o->anomalyDrag = (float)(-(2.0 / 3.0) * coef * tle->bstar / (e0 * eta));
    }
    o->anomalyStart = (float)cube(1.0 + (eta * cos(tle->anomaly)));
}

int sgp4_init(struct sgp4 *orbit, const struct tle *tle)
{
    const double e0 = tle->eccentricity;
    const double th = cos(tle->inclination);

    if ((tle->motion <= 0.0) || (e0 < 0.0) || (e0 >= 1.0))
        return -EDOM;

    // Recover the mean motion and the semimajor axis: n0'' and a0''
    const double beta2 = 1.0 - square(e0);
    const double k = 1.5 * K2 * ((3.0 * square(th)) - 1.0)
                   / (beta2 * sqrt(beta2));
    const double a1 = pow(KE / tle->motion, 2.0 / 3.0);
    const double d1 = k / square(a1);
    const double a0 =
        a1 * (1.0 - (d1 * ((1.0 / 3.0) + (d1 * (1.0 + (134.0 / 81.0 * d1))))));
    const double d0 = k / square(a0);
    const double n = tle->motion / (1.0 + d0);
    const double a = a0 / (1.0 - d0);

    if ((TWO_PI / n) >= DEEP_SPACE_MINUTES)
        return -ENOTSUP;

    const double perigeeKm = ((a * (1.0 - e0)) - 1.0) * EARTH_KM;
    if (perigeeKm < 0.0)
        return -EDOM;

    *orbit = (struct sgp4){
        .anomaly = tle->anomaly,
        .perigee = tle->perigee,
        .node = tle->node,
        .eccentricity = (float)e0,
        .inclination = (float)tle->inclination,
        .cosIncl = (float)th,
        .sinIncl = (float)sin(tle->inclination),
        .motion = (float)n,
        .axis = (float)a,
        .sinAnomaly = (float)sin(tle->anomaly),
    };
    gravityRates(orbit, a, n, th, beta2);
    dragTerms(orbit, tle, a, n, perigeeKm);
    return 0;
}

/*
 * Kepler's equation for E + omega, from U and the long-period axes.
 */
static float kepler(const float u, const float axn, const float ayn)
{
    float x = u;

    for (uint8_t i = 0; i < KEPLER_ROUNDS; i++) {
        const float sinX = sinf(x);
        const float cosX = cosf(x);
        const float step = (u - (ayn * cosX) + (axn * sinX) - x)
                         / (1.0f - (ayn * sinX) - (axn * cosX));
        x += step;
        if (fabsf(step) < KEPLER_ERROR)
            break;
    }

    return x;
}

static float wrap(const double angle)
{
    return (float)remainder(angle, TWO_PI);
}

/*
 * A polynomial of four terms, from the linear one.
 */
static double polynomial(const double c[4], const double t)
{
    return t * (c[0] + (t * (c[1] + (t * (c[2] + (t * c[3]))))));
}

int sgp4_propagate(const struct sgp4 *orbit, const double minutes,
                   struct sgp4State *out)
{
    const struct sgp4 *o = orbit;
    const double t = minutes;
    const float th = o->cosIncl;
    const float th2 = squaref(th);

    // Gravity and drag, the secular part
    const double mdf = o->anomaly + (o->anomalyRate * t);
    const float wave = 1.0f + (o->eta * cosf(wrap(mdf)));
    const float drag =
        (o->perigeeDrag * (float)t)
        + (o->anomalyDrag * ((wave * wave * wave) - o->anomalyStart));
    const float mp = wrap(mdf + drag);
    const float omega = wrap(o->perigee + (o->perigeeRate * t) - drag);
    const float node = wrap(o->node + (t * (o->nodeRate + (o->nodeDrag * t))));
    const float e = o->eccentricity - (float)(o->eccDrag * t)
                  - (o->eccWave * (sinf(mp) - o->sinAnomaly));
    const float shrink = (float)(1.0 - polynomial(o->axisDrag, t));
    const float a = o->axis * squaref(shrink);
    const float lonDrag = wrap(t * polynomial(o->lonDrag, t));

    if ((shrink <= 0.0f) || (e >= 1.0f) || (e < -0.001f) || (a < AXIS_DECAYED))
        return -EDOM;

    // Long periods; 1 + theta vanishes for an orbit straight backwards
    const float beta2 = 1.0f - squaref(e);
    const float n = (float)KE / (a * sqrtf(a));
    const float axn = e * cosf(omega);
    const float lp = (float)(A30 / (4.0 * K2)) * o->sinIncl / (a * beta2);
    const float lonL = 0.5f * lp * axn * (3.0f + (5.0f * th))
                     / fmaxf(1.0f + th, 1e-6f);
    const float ayn = (e * sinf(omega)) + lp;

    // Short periods, preliminary
    const float x = kepler(wrap(mp + omega + lonDrag + lonL), axn, ayn);
    const float sinX = sinf(x);
    const float cosX = cosf(x);
    const float esinE = (axn * sinX) - (ayn * cosX);
    const float el2 = squaref(axn) + squaref(ayn);
    const float pl = a * (1.0f - el2);
    if (pl <= 0.0f)
        return -EDOM;

    const float r = a * (1.0f - (axn * cosX) - (ayn * sinX));
    const float rdot = (float)KE * sqrtf(a) * esinE / r;
    const float rfdot = (float)KE * sqrtf(pl) / r;
    const float betaL = sqrtf(1.0f - el2);
    const float part = esinE / (1.0f + betaL);
    const float cosU = (a / r) * (cosX - axn + (ayn * part));
    const float sinU = (a / r) * (sinX - ayn - (axn * part));
    const float sin2u = 2.0f * sinU * cosU;
    const float cos2u = (2.0f * squaref(cosU)) - 1.0f;

    // Short periods, added
    const float kp = (float)K2 / pl;
    const float kp2 = kp / pl;
    const float rk = (r * (1.0f - (1.5f * kp2 * betaL * ((3.0f * th2) - 1.0f))))
                   + (0.5f * kp * (1.0f - th2) * cos2u);
    const float uk = atan2f(sinU, cosU)
                   - (0.25f * kp2 * ((7.0f * th2) - 1.0f) * sin2u);
    const float nodeK = node + (1.5f * kp2 * th * sin2u);
    const float ik = o->inclination + (1.5f * kp2 * th * o->sinIncl * cos2u);
    const float rdotK = rdot - (kp * n * (1.0f - th2) * sin2u);
    const float rfdotK =
        rfdot
        + (kp * n * (((1.0f - th2) * cos2u) - (1.5f * (1.0f - (3.0f * th2)))));

    // Orientation: the vectors M and N of the report, then U and V
    const float sinUk = sinf(uk);
    const float cosUk = cosf(uk);
    const float sinN = sinf(nodeK);
    const float cosN = cosf(nodeK);
    const float cosI = cosf(ik);
    const float mv[3] = { -sinN * cosI, cosN * cosI, sinf(ik) };
    const float nv[3] = { cosN, sinN, 0.0f };

    for (uint8_t i = 0; i < 3; i++) {
        const float uv = (mv[i] * sinUk) + (nv[i] * cosUk);
        const float vv = (mv[i] * cosUk) - (nv[i] * sinUk);
        out->position[i] = rk * uv * (float)EARTH_KM;
        out->velocity[i] = ((rdotK * uv) + (rfdotK * vv))
                         * (float)(EARTH_KM / 60.0);
    }

    return 0;
}
