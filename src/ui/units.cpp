#include "ui/units.h"
#include "config.h"
#include <Preferences.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float MM_PER_INCH = 25.4f;

Units::Mode Units::current = Units::MM;

void Units::load() {
    Preferences prefs;
    prefs.begin(PREFS_SYSTEM_NAMESPACE, true);
    uint8_t saved = prefs.getUChar("units", MM);
    prefs.end();
    current = saved <= FEET_INCHES ? (Mode)saved : MM;
}

void Units::save(Mode mode) {
    Preferences prefs;
    prefs.begin(PREFS_SYSTEM_NAMESPACE, false);
    prefs.putUChar("units", mode);
    prefs.end();
}

const char *Units::format(char *buf, size_t size, float mm, int decimals) {
    if (current == MM) {
        snprintf(buf, size, "%.*f", decimals, mm);
        return buf;
    }

    // Round first, so that 11.9999" becomes 1' 0" and not 12.000"
    double scale = pow(10, decimals);
    long long units = llround(fabs((double)mm) / MM_PER_INCH * scale);
    const char *sign = (mm < 0 && units != 0) ? "-" : "";
    long long units_per_foot = 12 * (long long)scale;
    if (current == FEET_INCHES && units >= units_per_foot) {
        long feet = (long)(units / units_per_foot);
        snprintf(buf, size, "%s%ld' %.*f\"", sign, feet, decimals, (units % units_per_foot) / scale);
    } else {
        snprintf(buf, size, "%s%.*f\"", sign, decimals, units / scale);
    }
    return buf;
}

const char *Units::formatWithUnit(char *buf, size_t size, float mm, int decimals) {
    format(buf, size, mm, decimals);
    if (current == MM) {
        size_t len = strlen(buf);
        snprintf(buf + len, size - len, " mm");
    }
    return buf;
}

// Digits with an optional decimal point. No sign, exponent or hex, which
// strtod() would accept.
static bool parseNumber(const char *&p, double *value) {
    double v = 0, place = 1;
    bool digits = false, point = false;
    for (;; p++) {
        if (isdigit((unsigned char)*p)) {
            digits = true;
            if (point) {
                place /= 10;
                v += (*p - '0') * place;
            } else {
                v = v * 10 + (*p - '0');
            }
        } else if (*p == '.' && !point) {
            point = true;
        } else {
            break;
        }
    }
    *value = v;
    return digits;
}

static void skipSpaces(const char *&p) {
    while (*p == ' ') p++;
}

bool Units::parse(const char *text, float *mm) {
    const char *p = text;
    skipSpaces(p);
    // The sign is for the whole length: -8' 3" is 99 inches below zero
    double sign = 1;
    if (*p == '-') {
        sign = -1;
        p++;
        skipSpaces(p);
    }

    double value;
    if (!parseNumber(p, &value)) return false;
    skipSpaces(p);

    if (current == MM) {
        if (*p) return false;
        *mm = (float)(sign * value);
        return true;
    }

    double inches = 0;
    if (*p == '\'') {
        inches = value * 12;
        p++;
        skipSpaces(p);
        if (!*p) {
            *mm = (float)(sign * inches * MM_PER_INCH);
            return true;
        }
        if (!parseNumber(p, &value)) return false;
        skipSpaces(p);
    }

    // What is left is "3", "3 1/2" or "1/2", with an optional inch mark
    double denominator;
    if (isdigit((unsigned char)*p)) {
        double numerator;
        if (!parseNumber(p, &numerator) || *p != '/') return false;
        p++;
        if (!parseNumber(p, &denominator) || denominator == 0) return false;
        value += numerator / denominator;
    } else if (*p == '/') {
        p++;
        if (!parseNumber(p, &denominator) || denominator == 0) return false;
        value /= denominator;
    }
    skipSpaces(p);
    if (*p == '"') p++;
    skipSpaces(p);
    if (*p) return false;

    *mm = (float)(sign * (inches + value) * MM_PER_INCH);
    return true;
}

const char *Units::formatFeed(char *buf, size_t size, float mm_per_min) {
    if (imperial()) {
        float ipm = mm_per_min / MM_PER_INCH;
        snprintf(buf, size, "%.*f", (ipm > 0.05f && ipm < 9.95f) ? 1 : 0, ipm);
    } else {
        snprintf(buf, size, "%.0f", mm_per_min);
    }
    return buf;
}

const char *Units::formatFeedWithUnit(char *buf, size_t size, float mm_per_min) {
    formatFeed(buf, size, mm_per_min);
    size_t len = strlen(buf);
    snprintf(buf + len, size - len, " %s", feedUnit());
    return buf;
}

// A fraction of an inch in 64ths or coarser, "3/16". False if it is not one.
static bool formatFraction(char *buf, size_t size, double inches, double tolerance) {
    for (int denominator = 2; denominator <= 64; denominator *= 2) {
        double numerator = round(inches * denominator);
        if (numerator >= 1 && numerator < denominator && fabs(inches - numerator / denominator) < tolerance) {
            snprintf(buf, size, "%d/%d", (int)numerator, denominator);
            return true;
        }
    }
    return false;
}

// Number without trailing zeros
static void formatShort(char *buf, size_t size, double value, int decimals) {
    snprintf(buf, size, "%.*f", decimals, value);
    if (!strchr(buf, '.')) return;
    char *end = buf + strlen(buf) - 1;
    while (*end == '0') *end-- = '\0';
    if (*end == '.') *end = '\0';
}

const char *Units::formatStep(char *buf, size_t size, float mm) {
    if (current == MM) {
        snprintf(buf, size, "%g", mm);
        return buf;
    }
    float inches = mm / MM_PER_INCH;
    float feet = roundf(inches / 12);
    if (current == FEET_INCHES && feet >= 1 && fabsf(inches - feet * 12) < 0.0005f) {
        snprintf(buf, size, "%.0f'", feet);
        return buf;
    }
    if (formatFraction(buf, size, inches, 0.00001)) {
        size_t len = strlen(buf);
        snprintf(buf + len, size - len, "\"");
        return buf;
    }
    snprintf(buf, size, "%g\"", roundf(inches * 1000) / 1000);
    // ".01" instead of "0.01" to fit the small step buttons
    if (buf[0] == '0' && buf[1] == '.') memmove(buf, buf + 1, strlen(buf));
    return buf;
}

const char *Units::formatEntry(char *buf, size_t size, float mm) {
    if (current == MM) {
        formatShort(buf, size, mm, 3);
        return buf;
    }
    double inches = round((double)mm / MM_PER_INCH * 1e6) / 1e6;  // Float noise
    char number[24];
    if (current == INCHES) {
        formatShort(number, sizeof(number), inches, 4);
        snprintf(buf, size, "%s\"", number);
        return buf;
    }

    int feet = (int)((inches + 0.00005) / 12);
    inches -= feet * 12.0;
    if (inches < 0.00005) inches = 0;
    size_t len = 0;
    buf[0] = '\0';
    if (feet) {
        len = snprintf(buf, size, "%d'", feet);
        if (inches == 0 || len >= size) return buf;
        len += snprintf(buf + len, size - len, " ");
        if (len >= size) return buf;
    }
    double whole = floor(inches);
    if (formatFraction(number, sizeof(number), inches - whole, 0.00001)) {
        if (whole > 0) snprintf(buf + len, size - len, "%.0f %s\"", whole, number);
        else snprintf(buf + len, size - len, "%s\"", number);
    } else {
        formatShort(number, sizeof(number), inches, 4);
        snprintf(buf + len, size - len, "%s\"", number);
    }
    return buf;
}

const char *Units::formatFeedEntry(char *buf, size_t size, float mm_per_min) {
    if (imperial()) formatShort(buf, size, mm_per_min / MM_PER_INCH, 1);
    else snprintf(buf, size, "%.0f", mm_per_min);
    return buf;
}

bool Units::readEntry(const char *text, float *mm) {
    char shown[32];
    if (strcmp(text, formatEntry(shown, sizeof(shown), *mm)) == 0) return true;
    float value;
    if (!parse(text, &value) || value < 0) return false;
    *mm = value;
    return true;
}

bool Units::readFeedEntry(const char *text, int *mm_per_min) {
    char shown[32];
    if (strcmp(text, formatFeedEntry(shown, sizeof(shown), *mm_per_min)) == 0) return true;
    double value;
    const char *p = text;
    skipSpaces(p);
    if (!parseNumber(p, &value)) return false;
    skipSpaces(p);
    if (*p) return false;
    if (imperial()) value *= MM_PER_INCH;
    *mm_per_min = (int)lround(fmin(value, 1000000));
    return true;
}

int Units::parseStepList(const char *text, float *mm, int max, const char **error) {
    int count = 0;
    while (true) {
        char item[24];
        size_t len = strcspn(text, ",");
        bool last = text[len] == '\0';
        if (len >= sizeof(item)) {
            *error = "Value too long";
            return 0;
        }
        memcpy(item, text, len);
        item[len] = '\0';
        text += len + (last ? 0 : 1);
        if (strspn(item, " ") == len) {  // "10,1," is fine
            if (!last) continue;
            if (count == 0) *error = "Step list cannot be empty";
            return count;
        }
        if (count == max) {
            *error = "Maximum 5 values allowed";
            return 0;
        }
        float value;
        if (!parse(item, &value)) {
            *error = imperial() ? "Use values like 1/4, 0.25 or 1'" : "Invalid number format";
            return 0;
        }
        // 0.0099 and not 0.01, which a float can't hold exactly
        if (value < 0.0099f || value > 10000.0f) {
            *error = imperial() ? "Values must be 0.001\" to 32'" : "Values must be 0.01-10000";
            return 0;
        }
        mm[count++] = value;
        if (last) return count;
    }
}
