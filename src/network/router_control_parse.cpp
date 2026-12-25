// Parsing of FluidNC's replies to RouterControl's queries. Separate from the
// rest so that sim/test/units_test.cpp can test it on its own.
#include "network/router_control.h"

// "[MSG:INFO: User Digital Output: 0 on Pin:gpio.26]", attributes such as
// ":low" may follow the pin name
bool RouterControl::parseOutputLine(const char *line, int *number, int *gpio, bool *active_low) {
    const char *p = strstr(line, "User Digital Output:");
    if (!p) return false;
    if (sscanf(p + 20, "%d", number) != 1 || *number < 0 || *number >= MAX_OUTPUTS) return false;
    *gpio = -1;
    const char *pin = strstr(p, "gpio.");
    if (pin && sscanf(pin + 5, "%d", gpio) != 1) *gpio = -1;
    *active_low = strstr(p, ":low") != nullptr;
    return true;
}

// "26 GPIO26 O67108864 I1": pin number, function, output register bit, input
bool RouterControl::parseGpioLine(const char *line, int gpio, bool *high) {
    int number, chars = 0;
    if (sscanf(line, "%d %*s%n", &number, &chars) < 1 || number != gpio || chars == 0) return false;
    const char *p = strstr(line + chars, " O");
    if (!p || p[2] < '0' || p[2] > '9') return false;
    *high = strtoul(p + 2, nullptr, 10) != 0;
    return true;
}
