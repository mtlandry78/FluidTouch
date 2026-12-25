#ifndef ROUTER_CONTROL_H
#define ROUTER_CONTROL_H

#include <Arduino.h>

// Controls a router (or any tool) that FluidNC switches through one of its user
// digital outputs (M62/M63 P<n>), and stops the machine in a way that turns that
// output off.
//
// FluidNC's safety-door hold and feed hold leave user outputs alone, and FluidNC
// doesn't read G-code from this display while a file runs, so M63 can't be sent
// mid-job. The only way to switch the output off then is a soft reset. A reset
// while moving loses position, so stop() holds first and resets once FluidNC
// reports that the machine is standing still.
//
// FluidNC doesn't include user outputs in its status reports. The state shown is
// read back from the controller's GPIO register ($GPIO/Dump) when the machine is
// idle; see the State values for what is known at other times.
class RouterControl {
public:
    // Values of MachineConfig::router_output (0-7 = user digital output number)
    static const int OUTPUT_AUTO = -1;  // Use the lowest output FluidNC reports
    static const int OUTPUT_NONE = -2;  // No router on a user output

    enum State {
        STATE_NOT_USED,  // No router output
        STATE_UNKNOWN,   // Not read yet
        STATE_OFF,
        STATE_ON,
        STATE_JOB        // A file is running and switches the output itself
    };

    static void init();                  // Load the setting for the selected machine
    static void setOutput(int setting);  // Apply a changed setting (does not save it)
    static int setting() { return output_setting; }

    // Resolved output number, or -1 when there is none (or it isn't known yet)
    static int output();
    static State state();
    // False when the state comes from the last command sent instead of the pin
    static bool isMeasured() { return measured; }

    static void turnOn();   // Only when idle
    static void turnOff();  // Uses stop() when M63 can't be sent

    // Stop the machine. With a router output: hold, then soft reset, which
    // cancels the job and switches the output off. Without one: safety-door hold.
    static void stop();
    // Stop and cancel the job in every case: hold, then soft reset
    static void cancelJob();
    // True until the status reports show the result of a stop
    static bool isStopping();

    static void loop();
    // Called with every line from FluidNC. Returns true for replies to this
    // module's own queries, which should not be shown or parsed further.
    static bool handleLine(const char *line);

    // Exposed for tests
    static bool parseOutputLine(const char *line, int *number, int *gpio, bool *active_low);
    static bool parseGpioLine(const char *line, int gpio, bool *high);

private:
    enum Query { QUERY_NONE, QUERY_OUTPUTS, QUERY_GPIO };
    static const int MAX_OUTPUTS = 8;

    static void startQuery(Query q);
    static void finishQuery();
    static void sendReset();
    static void refreshSoon(uint32_t delay_ms);

    static int output_setting;
    static bool outputs_known;                 // The startup log was read completely
    static uint8_t outputs_present;            // Bit n: digital output n is configured
    static int8_t output_gpio[MAX_OUTPUTS];    // ESP32 GPIO, or -1 (e.g. an I2SO pin)
    static bool output_low[MAX_OUTPUTS];       // Active-low pin

    static bool state_known;
    static bool state_on;
    static bool measured;

    static Query query;
    static bool query_replied;       // At least one line of the reply has arrived
    static bool query_got_state;
    static uint32_t query_sent_ms;
    static uint32_t next_read_ms;    // 0 = no read scheduled
    static int failed_reads;
    static bool was_connected;
    static bool was_busy;
    static bool check_after_reset;   // Confirm that the reset switched the output off
    static uint32_t connected_ms;

    static uint32_t stop_started_ms;
    static uint32_t stop_poll_ms;
    static uint32_t reset_sent_ms;
};

#endif // ROUTER_CONTROL_H
