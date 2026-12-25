#include "network/router_control.h"
#include "network/fluidnc_client.h"
#include "ui/machine_config.h"

// How long a stop waits for the machine to come to rest before resetting anyway
static const uint32_t STOP_TIMEOUT_MS = 2000;
static const uint32_t STOP_POLL_MS = 50;
static const uint32_t STOP_SETTLE_MS = 700;
static const uint32_t QUERY_TIMEOUT_MS = 3000;
// Let the startup commands finish before the first query
static const uint32_t CONNECT_SETTLE_MS = 1500;
static const uint32_t READ_INTERVAL_MS = 10000;
static const int MAX_FAILED_READS = 3;

int RouterControl::output_setting = RouterControl::OUTPUT_AUTO;
bool RouterControl::outputs_known = false;
uint8_t RouterControl::outputs_present = 0;
int8_t RouterControl::output_gpio[MAX_OUTPUTS] = {-1, -1, -1, -1, -1, -1, -1, -1};
bool RouterControl::output_low[MAX_OUTPUTS] = {};
bool RouterControl::state_known = false;
bool RouterControl::state_on = false;
bool RouterControl::measured = false;
RouterControl::Query RouterControl::query = RouterControl::QUERY_NONE;
bool RouterControl::query_replied = false;
bool RouterControl::query_got_state = false;
uint32_t RouterControl::query_sent_ms = 0;
uint32_t RouterControl::next_read_ms = 0;
int RouterControl::failed_reads = 0;
bool RouterControl::was_connected = false;
bool RouterControl::was_busy = false;
bool RouterControl::check_after_reset = false;
uint32_t RouterControl::connected_ms = 0;
uint32_t RouterControl::stop_started_ms = 0;
uint32_t RouterControl::stop_poll_ms = 0;
uint32_t RouterControl::reset_sent_ms = 0;

void RouterControl::init() {
    MachineConfig config;
    if (MachineConfigManager::getSelectedMachine(config)) {
        output_setting = config.router_output;
    }
}

void RouterControl::setOutput(int setting) {
    if (setting == output_setting) return;
    output_setting = setting;
    state_known = false;
    measured = false;
    failed_reads = 0;
    refreshSoon(0);
}

int RouterControl::output() {
    if (output_setting >= 0) return output_setting;
    if (output_setting == OUTPUT_NONE) return -1;
    for (int i = 0; i < MAX_OUTPUTS; i++) {
        if (outputs_present & (1 << i)) return i;
    }
    return -1;
}

RouterControl::State RouterControl::state() {
    if (output() < 0) return STATE_NOT_USED;
    if (FluidNCClient::getStatus().is_sd_printing) return STATE_JOB;
    if (!state_known) return STATE_UNKNOWN;
    return state_on ? STATE_ON : STATE_OFF;
}

void RouterControl::refreshSoon(uint32_t delay_ms) {
    next_read_ms = millis() + delay_ms;
    if (next_read_ms == 0) next_read_ms = 1;
}

void RouterControl::turnOn() {
    if (output() < 0 || !FluidNCClient::getStatus().isIdle()) return;
    char cmd[16];
    snprintf(cmd, sizeof(cmd), "M62 P%d\n", output());
    FluidNCClient::sendCommand(cmd);
    state_known = true;
    state_on = true;
    measured = false;  // Until it is read back
    refreshSoon(300);
}

void RouterControl::turnOff() {
    if (output() < 0) return;
    // FluidNC only accepts M63 when idle
    if (!FluidNCClient::getStatus().isIdle()) {
        stop();
        return;
    }
    char cmd[16];
    snprintf(cmd, sizeof(cmd), "M63 P%d\n", output());
    FluidNCClient::sendCommand(cmd);
    state_known = true;
    state_on = false;
    measured = false;
    refreshSoon(300);
}

void RouterControl::stop() {
    if (!FluidNCClient::isConnected()) return;

    // Without a router output the safety-door hold stops everything FluidNC
    // controls, and the job can still be resumed. When the outputs haven't been
    // read yet, assume there may be a router.
    bool no_router = output_setting == OUTPUT_NONE ||
                     (output_setting == OUTPUT_AUTO && outputs_known && outputs_present == 0);
    if (no_router) {
        Serial.println("[Router] STOP - safety-door hold (0x84)");
        FluidNCClient::sendCommand("\x84");
        return;
    }
    cancelJob();
}

void RouterControl::cancelJob() {
    if (!FluidNCClient::isConnected()) return;

    const FluidNCStatus &status = FluidNCClient::getStatus();
    // FluidNC reports Idle during a G4 dwell inside a running file
    bool may_move = status.state == STATE_RUN || status.state == STATE_JOG ||
                    status.state == STATE_HOLD || status.state == STATE_DOOR ||
                    (status.state == STATE_IDLE && status.is_sd_printing);
    if (may_move) {
        // Pressing STOP again while it waits must not restart the timeout
        if (stop_started_ms != 0) return;
        Serial.println("[Router] STOP - feed hold, then reset");
        FluidNCClient::sendCommand("!");
        FluidNCClient::requestStatusReport();
        stop_started_ms = millis();
        if (stop_started_ms == 0) stop_started_ms = 1;
        stop_poll_ms = stop_started_ms;
        return;
    }
    // Nothing is moving (or homing, which ignores a hold)
    Serial.println("[Router] STOP - reset");
    sendReset();
}

bool RouterControl::isStopping() {
    // FluidNC reports every 250 ms, so "Hold" can still be the last known state
    // for a moment after the reset
    return stop_started_ms != 0 || (reset_sent_ms != 0 && millis() - reset_sent_ms < STOP_SETTLE_MS);
}

void RouterControl::sendReset() {
    stop_started_ms = 0;
    reset_sent_ms = millis();
    FluidNCClient::sendCommand("\x18");
    // The reset switches every user output off; read the pin to confirm it
    state_known = false;
    measured = false;
    query = QUERY_NONE;
    check_after_reset = true;
    refreshSoon(800);
}

void RouterControl::startQuery(Query q) {
    query = q;
    query_replied = false;
    query_got_state = false;
    query_sent_ms = millis();
    FluidNCClient::sendCommand(q == QUERY_OUTPUTS ? "$SS\n" : "$GPIO/Dump\n");
}

void RouterControl::finishQuery() {
    if (query == QUERY_OUTPUTS) {
        outputs_known = true;
        refreshSoon(0);
    } else if (query == QUERY_GPIO && !query_got_state) {
        failed_reads++;
        measured = false;
    }
    query = QUERY_NONE;
}

void RouterControl::loop() {
    uint32_t now = millis();
    bool connected = FluidNCClient::isConnected();
    if (connected != was_connected) {
        was_connected = connected;
        connected_ms = now;
        // The controller may have restarted or been changed meanwhile
        state_known = false;
        measured = false;
        outputs_known = false;
        failed_reads = 0;
        query = QUERY_NONE;
        stop_started_ms = 0;
    }
    if (!connected) return;

    const FluidNCStatus &status = FluidNCClient::getStatus();

    if (stop_started_ms != 0) {
        // Reports made before the stop was sent don't count
        bool fresh = (int32_t)(status.last_update_ms - stop_started_ms) > 0;
        bool at_rest = status.isIdle() || status.state == STATE_ALARM ||
                       (status.state == STATE_HOLD && status.substate == 0) ||
                       (status.state == STATE_DOOR && status.substate <= 1);
        if ((fresh && at_rest) || now - stop_started_ms >= STOP_TIMEOUT_MS) {
            Serial.printf("[Router] STOP - reset after %lu ms\n", (unsigned long)(now - stop_started_ms));
            sendReset();
        } else if (now - stop_poll_ms >= STOP_POLL_MS) {
            stop_poll_ms = now;
            FluidNCClient::requestStatusReport();
        }
        return;
    }

    // While the machine is busy the file or a jog may change the output
    bool idle = status.isIdle();
    if (!idle) {
        was_busy = true;
        if (status.is_sd_printing) {
            state_known = false;
            measured = false;
        }
        if (query != QUERY_NONE && now - query_sent_ms >= QUERY_TIMEOUT_MS) query = QUERY_NONE;
        // An alarm stops G-code but FluidNC still answers queries
        if (status.state != STATE_ALARM) return;
    } else if (was_busy) {
        was_busy = false;
        refreshSoon(200);
    }

    // A soft reset switches the outputs off. If the pin says otherwise, send M63 too.
    if (check_after_reset && state_known && measured) {
        check_after_reset = false;
        if (state_on && idle) {
            Serial.println("[Router] Still on after the reset - sending M63");
            turnOff();
        }
    }

    if (query != QUERY_NONE) {
        if (now - query_sent_ms < QUERY_TIMEOUT_MS) return;
        Serial.println("[Router] No answer to query");
        if (query == QUERY_GPIO) failed_reads++;
        query = QUERY_NONE;
        refreshSoon(READ_INTERVAL_MS);
        return;
    }

    if (now - connected_ms < CONNECT_SETTLE_MS || output_setting == OUTPUT_NONE) return;
    // A file listing collects every line until "ok", so don't interleave with it
    if (FluidNCClient::hasMessageCallback()) return;
    if (next_read_ms != 0 && (int32_t)(now - next_read_ms) < 0) return;

    if (!outputs_known) {
        startQuery(QUERY_OUTPUTS);
        return;
    }
    int out = output();
    if (out < 0 || output_gpio[out] < 0 || failed_reads >= MAX_FAILED_READS) return;
    startQuery(QUERY_GPIO);
    refreshSoon(READ_INTERVAL_MS);
}

bool RouterControl::handleLine(const char *line) {
    // Startup banner: the controller was reset, which switches the outputs off
    if (strncmp(line, "Grbl ", 5) == 0) {
        state_known = false;
        measured = false;
        query = QUERY_NONE;
        refreshSoon(500);
        return false;
    }
    if (query == QUERY_NONE || line[0] == '<' || strncmp(line, "[GC:", 4) == 0 ||
        strncmp(line, "ALARM:", 6) == 0 || strncmp(line, "PING", 4) == 0 ||
        strcmp(line, "[MSG:RST]") == 0) {
        return false;
    }
    if (strncmp(line, "error:", 6) == 0) {
        // Unknown command, or refused: FluidNC won't answer this query
        if (query == QUERY_GPIO) failed_reads = MAX_FAILED_READS;
        if (query == QUERY_OUTPUTS) refreshSoon(READ_INTERVAL_MS);
        query = QUERY_NONE;
        return true;
    }
    if (strcmp(line, "ok") == 0) {
        // An "ok" before any reply line belongs to an earlier command
        if (!query_replied) return false;
        finishQuery();
        return true;
    }
    if (query == QUERY_OUTPUTS) {
        if (strncmp(line, "[MSG:", 5) != 0) return false;
        if (!query_replied) {
            query_replied = true;
            outputs_present = 0;
        }
        int number, gpio;
        bool low;
        if (parseOutputLine(line, &number, &gpio, &low)) {
            outputs_present |= 1 << number;
            output_gpio[number] = gpio;
            output_low[number] = low;
            Serial.printf("[Router] FluidNC has digital output %d on GPIO %d\n", number, gpio);
        }
        return true;
    }
    // The GPIO dump is plain lines; bracketed ones are something else
    if (line[0] == '[') return false;
    query_replied = true;
    int out = output();
    bool high;
    if (out >= 0 && parseGpioLine(line, output_gpio[out], &high)) {
        state_on = high != output_low[out];
        state_known = true;
        measured = true;
        query_got_state = true;
        failed_reads = 0;
    }
    return true;
}
