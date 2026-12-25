#ifndef UI_UNITS_H
#define UI_UNITS_H

#include <stddef.h>
#include <stdint.h>

// Units used to show and enter lengths and feed rates. FluidTouch and FluidNC
// always talk in mm (G21); only what is on the screen changes. The A axis is
// shown as FluidNC reports it, whatever the units are.
class Units {
public:
    enum Mode : uint8_t {
        MM = 0,
        INCHES = 1,      // 99.125"
        FEET_INCHES = 2  // 8' 3.125"
    };

    static void load();  // Read the saved setting (once, before the UI is built)
    static Mode mode() { return current; }
    static void save(Mode mode);  // Takes effect after a restart
    static bool imperial() { return current != MM; }

    // Length in mm -> "123.456", "4.860\"" or "8' 3.125\""
    static const char *format(char *buf, size_t size, float mm, int decimals = 3);
    // As format(), with "mm" added in millimeter mode
    static const char *formatWithUnit(char *buf, size_t size, float mm, int decimals = 3);
    // Text typed on a keypad -> mm. In the inch modes this takes 99.5, 99.5",
    // 3 1/2", 8', 8' 3 1/2" and -8' 3.125; a bare number is inches.
    static bool parse(const char *text, float *mm);

    // Feed rate in mm/min -> number only, "3000" or "118"
    static const char *formatFeed(char *buf, size_t size, float mm_per_min);
    static const char *feedUnit() { return imperial() ? "in/min" : "mm/min"; }
    // Number and unit, "3000 mm/min"
    static const char *formatFeedWithUnit(char *buf, size_t size, float mm_per_min);

    // Jog step in mm -> "10", "0.1", or 1", 1/16", .01"
    static const char *formatStep(char *buf, size_t size, float mm);

private:
    static Mode current;
};

#endif // UI_UNITS_H
