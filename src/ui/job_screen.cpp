#include "ui/job_screen.h"
#include "ui/ui_theme.h"
#include "ui/ui_tabs.h"
#include "ui/units.h"
#include "network/fluidnc_client.h"
#include "network/router_control.h"
#include "config.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <math.h>
#include <string.h>

// How much of the file to read for its details and the first M62
static const int LINES_TO_READ = 60;
static const uint32_t READ_TIMEOUT_MS = 5000;
// A started file that never shows up in the status reports was refused or was over at once
static const uint32_t START_TIMEOUT_MS = 5000;

char JobScreen::path[256] = "";
JobInfo JobScreen::info;
bool JobScreen::reading = false;
uint32_t JobScreen::read_started_ms = 0;
lv_obj_t *JobScreen::dialog = nullptr;
lv_obj_t *JobScreen::content = nullptr;
lv_obj_t *JobScreen::lbl_note = nullptr;
lv_obj_t *JobScreen::btn_start = nullptr;
lv_obj_t *JobScreen::lbl_start = nullptr;
lv_obj_t *JobScreen::btn_trace = nullptr;
bool JobScreen::tracking = false;
bool JobScreen::tracking_trace = false;
bool JobScreen::job_seen = false;
uint32_t JobScreen::job_started_ms = 0;
uint32_t JobScreen::job_faults = 0;
char JobScreen::next_path[256] = "";
char JobScreen::next_bit[72] = "";
float JobScreen::last_z_offset = 0;
lv_obj_t *JobScreen::bit_dialog = nullptr;
lv_obj_t *JobScreen::lbl_bit_router = nullptr;
lv_obj_t *JobScreen::btn_bit_off = nullptr;

static String jsonBuffer;

// ========== READING THE FILE ==========

void JobScreen::open(const char *file_path) {
    if (!FluidNCClient::isConnected()) return;
    close();
    strncpy(path, file_path, sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    info.clear();
    reading = true;
    read_started_ms = millis();
    jsonBuffer = "";
    show();

    FluidNCClient::setMessageCallback([](const char *line) { handleLine(line); });
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "$File/ShowSome=%d,%s\n", LINES_TO_READ, path);
    FluidNCClient::sendCommand(cmd);
}

void JobScreen::handleLine(const char *line) {
    if (!reading || line[0] == '<') return;
    if (strncmp(line, "error:", 6) == 0) {
        finishReading(false);
    } else if (strcmp(line, "ok") == 0) {
        // An "ok" before the reply belongs to an earlier command
        if (jsonBuffer.length() > 0) finishReading(true);
    } else if (strncmp(line, "[JSON:", 6) == 0) {
        // The reply comes in pieces, each wrapped in [JSON:...]
        size_t len = strlen(line);
        if (line[len - 1] == ']') len--;
        jsonBuffer += String(line).substring(6, len);
    }
}

void JobScreen::finishReading(bool ok) {
    reading = false;
    FluidNCClient::clearMessageCallback();
    if (ok) {
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, jsonBuffer);
        if (error) {
            Serial.printf("[Job] Can't read the file details: %s\n", error.c_str());
        } else {
            for (JsonVariant line : doc["file_lines"].as<JsonArray>()) {
                const char *text = line.as<const char*>();
                if (text) info.parseLine(text);
            }
        }
    }
    jsonBuffer = "";
    showDetails();
}

// ========== DIALOG ==========

static lv_obj_t *createDialog(lv_obj_t **content, int width, int height, lv_color_t border) {
    lv_obj_t *backdrop = lv_obj_create(lv_screen_active());
    lv_obj_set_size(backdrop, SCREEN_WIDTH, SCREEN_HEIGHT);
    lv_obj_center(backdrop);
    lv_obj_set_style_bg_color(backdrop, UITheme::BG_BLACK, 0);
    lv_obj_set_style_bg_opa(backdrop, LV_OPA_70, 0);
    lv_obj_set_style_border_width(backdrop, 0, 0);
    lv_obj_clear_flag(backdrop, LV_OBJ_FLAG_SCROLLABLE);

    *content = lv_obj_create(backdrop);
    lv_obj_set_size(*content, width, height);
    lv_obj_center(*content);
    lv_obj_set_style_bg_color(*content, UITheme::BG_DARK, 0);
    lv_obj_set_style_border_color(*content, border, 0);
    lv_obj_set_style_border_width(*content, 3, 0);
    lv_obj_set_style_pad_all(*content, 20, 0);
    lv_obj_clear_flag(*content, LV_OBJ_FLAG_SCROLLABLE);
    return backdrop;
}

static lv_obj_t *createButton(lv_obj_t *parent, const char *text, lv_color_t color, int width,
                              lv_align_t align, int x, lv_event_cb_t callback) {
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, width, 55);
    lv_obj_align(btn, align, x, 0);
    lv_obj_set_style_bg_color(btn, color, 0);
    lv_obj_add_event_cb(btn, callback, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_center(label);
    return btn;
}

static lv_obj_t *createText(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color,
                            int x, int y, int width) {
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, width);
    return label;
}

void JobScreen::close() {
    if (reading) {
        reading = false;
        jsonBuffer = "";
        FluidNCClient::clearMessageCallback();
    }
    if (dialog) lv_obj_delete(dialog);
    dialog = content = lbl_note = btn_start = lbl_start = btn_trace = nullptr;
}

void JobScreen::show() {
    dialog = createDialog(&content, 720, 420, UITheme::ACCENT_PRIMARY);

    const char *name = strrchr(path, '/');
    lv_obj_t *title = createText(content, name ? name + 1 : path, &lv_font_montserrat_24,
                                 UITheme::TEXT_LIGHT, 0, 0, 670);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_height(title, 30);

    lbl_note = createText(content, "Reading the file...", &lv_font_montserrat_18, UITheme::UI_INFO, 0, 50, 670);

    createButton(content, "Cancel", UITheme::BG_BUTTON, 200, LV_ALIGN_BOTTOM_LEFT, 0,
                 [](lv_event_t *e) { close(); });
    btn_trace = createButton(content, "Trace outline", UITheme::ACCENT_PRIMARY, 220, LV_ALIGN_BOTTOM_MID, 0,
                             [](lv_event_t *e) { start(true); });
    lv_obj_add_flag(btn_trace, LV_OBJ_FLAG_HIDDEN);
    btn_start = createButton(content, LV_SYMBOL_PLAY " Start", UITheme::BTN_PLAY, 200, LV_ALIGN_BOTTOM_RIGHT, 0,
                             [](lv_event_t *e) { start(false); });
    lbl_start = lv_obj_get_child(btn_start, 0);
    lv_obj_add_state(btn_start, LV_STATE_DISABLED);
}

void JobScreen::addRow(const char *name, const char *value, int y) {
    createText(content, name, &lv_font_montserrat_20, UITheme::TEXT_MEDIUM, 0, y, 120);
    lv_obj_t *label = createText(content, value, &lv_font_montserrat_20, UITheme::TEXT_LIGHT, 125, y, 545);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_height(label, 25);
}

void JobScreen::showDetails() {
    if (!dialog) return;

    int y = 48;
    const int row = 34;
    char buf[128], a[24], b[24];
    if (info.bit[0]) {
        addRow("Bit", info.bit, y);
        y += row;
    }
    if (info.has_size) {
        const char *axes[] = {"X", "Y"};
        for (int i = 0; i < 2; i++) {
            char size[24];
            snprintf(buf, sizeof(buf), "%s, from %s to %s",
                     Units::formatWithUnit(size, sizeof(size), info.max[i] - info.min[i], 2),
                     Units::format(a, sizeof(a), info.min[i], 2), Units::format(b, sizeof(b), info.max[i], 2));
            addRow(axes[i], buf, y);
            y += row;
        }
        snprintf(buf, sizeof(buf), "%s below the Z zero",
                 Units::formatWithUnit(a, sizeof(a), info.min[2] < 0 ? -info.min[2] : 0, 3));
        addRow("Depth", buf, y);
        y += row;
    }
    if (info.seconds) {
        uint32_t minutes = (info.seconds + 59) / 60;
        if (minutes >= 60) {
            snprintf(buf, sizeof(buf), "About %lu h %lu min", (unsigned long)(minutes / 60), (unsigned long)(minutes % 60));
        } else {
            snprintf(buf, sizeof(buf), "About %lu min", (unsigned long)minutes);
        }
        addRow("Run time", buf, y);
        y += row;
    }
    if (info.file_number) {
        snprintf(buf, sizeof(buf), "File %d of %d%s%s", info.file_number, info.file_count,
                 info.next_bit[0] ? ", then " : "", info.next_bit);
        addRow("Bits", buf, y);
        y += row;
    }

    // Anything that needs attention goes below the details
    const char *note = "";
    lv_color_t color = UITheme::UI_INFO;
    int router = RouterControl::output();
    bool wrong_output = router >= 0 && info.output_on >= 0 && info.output_on != router;
    bool same_z = hasNext() && strcmp(path, next_path) == 0 &&
                  fabsf(FluidNCClient::getStatus().wco_z - last_z_offset) < 0.002f;
    if (wrong_output) {
        snprintf(buf, sizeof(buf), LV_SYMBOL_WARNING " This file turns on output %d, but the router is on output %d. "
                 "The router will NOT start.", info.output_on, router);
        note = buf;
        color = UITheme::STATE_ALARM;
        lv_label_set_text(lbl_start, "Start anyway");
        lv_obj_set_style_bg_color(btn_start, UITheme::BTN_ESTOP, 0);
    } else if (same_z) {
        note = LV_SYMBOL_WARNING " Z zero is the same as for the last bit. Set it again if you changed the bit.";
        color = UITheme::UI_WARNING;
    } else if (!info.hasDetails()) {
        note = "This file has no job details.";
        color = UITheme::TEXT_MEDIUM;
    }
    lv_label_set_text(lbl_note, note);
    lv_obj_set_style_text_color(lbl_note, color, 0);
    lv_obj_set_y(lbl_note, y + 6);

    if (info.trace[0]) lv_obj_clear_flag(btn_trace, LV_OBJ_FLAG_HIDDEN);
    refreshButtons();
}

static void setEnabled(lv_obj_t *btn, bool enabled) {
    if (lv_obj_has_state(btn, LV_STATE_DISABLED) != enabled) return;
    if (enabled) lv_obj_clear_state(btn, LV_STATE_DISABLED);
    else lv_obj_add_state(btn, LV_STATE_DISABLED);
}

void JobScreen::refreshButtons() {
    if (!dialog || reading) return;
    bool idle = FluidNCClient::getStatus().isIdle();
    setEnabled(btn_start, idle);
    // Tracing needs the router off, as read from the controller
    RouterControl::State router = RouterControl::state();
    bool router_off = router == RouterControl::STATE_NOT_USED ||
                      (router == RouterControl::STATE_OFF && RouterControl::isMeasured());
    setEnabled(btn_trace, idle && router_off);
}

// ========== RUNNING ==========

// Path of a file in the same folder as `path`
static void siblingPath(const char *path, const char *name, char *out, size_t size) {
    const char *slash = strrchr(path, '/');
    int folder = slash ? (int)(slash - path) + 1 : 0;
    snprintf(out, size, "%.*s%s", folder, path, name);
}

void JobScreen::start(bool trace) {
    if (!FluidNCClient::getStatus().isIdle()) return;

    char file[256];
    if (trace) {
        siblingPath(path, info.trace, file, sizeof(file));
    } else {
        strncpy(file, path, sizeof(file) - 1);
        file[sizeof(file) - 1] = '\0';
        next_path[0] = '\0';
        last_z_offset = FluidNCClient::getStatus().wco_z;
    }

    tracking = true;
    tracking_trace = trace;
    job_seen = false;
    job_started_ms = millis();
    job_faults = FluidNCClient::faultCount();

    char cmd[300];
    snprintf(cmd, sizeof(cmd), "%s%s\n",
             strncmp(file, "/localfs/", 9) == 0 ? "$LocalFS/Run=" : "$SD/Run=", file);
    FluidNCClient::sendCommand(cmd);
    close();

    // Switch to the Status tab (index 0) to monitor progress
    lv_obj_t *tabview = UITabs::getTabview();
    if (tabview) lv_tabview_set_active(tabview, 0, LV_ANIM_OFF);
}

void JobScreen::trackJob() {
    if (!tracking) return;
    const FluidNCStatus &status = FluidNCClient::getStatus();

    // After an error, alarm or reset nobody knows how far the file got
    if (FluidNCClient::faultCount() != job_faults || status.state == STATE_ALARM) {
        tracking = false;
        return;
    }
    if (status.is_sd_printing) {
        job_seen = true;
        return;
    }
    if (!job_seen) {
        if (millis() - job_started_ms > START_TIMEOUT_MS) tracking = false;
        return;
    }
    if (status.state != STATE_IDLE) return;  // Finishing the last moves

    tracking = false;
    if (tracking_trace) {
        char again[256];
        strcpy(again, path);
        open(again);
    } else if (info.next[0]) {
        siblingPath(path, info.next, next_path, sizeof(next_path));
        strcpy(next_bit, info.next_bit);
        showBitChange();
    }
}

void JobScreen::openNext() {
    if (!hasNext()) return;
    char file[256];
    strcpy(file, next_path);
    open(file);
}

// ========== BIT CHANGE ==========

void JobScreen::showBitChange() {
    if (bit_dialog) lv_obj_delete(bit_dialog);

    lv_obj_t *box;
    bit_dialog = createDialog(&box, 720, 380, UITheme::STATE_HOLD);
    createText(box, "Change the bit", &lv_font_montserrat_24, UITheme::STATE_HOLD, 0, 0, 670);

    char text[160];
    snprintf(text, sizeof(text), "Next bit: %s", next_bit[0] ? next_bit : "see your CAM setup");
    createText(box, text, &lv_font_montserrat_22, UITheme::TEXT_LIGHT, 0, 42, 670);

    lbl_bit_router = createText(box, "", &lv_font_montserrat_20, UITheme::TEXT_MEDIUM, 0, 88, 430);
    btn_bit_off = lv_button_create(box);
    lv_obj_set_size(btn_bit_off, 200, 45);
    lv_obj_set_pos(btn_bit_off, 474, 78);
    lv_obj_set_style_bg_color(btn_bit_off, UITheme::BTN_ESTOP, 0);
    lv_obj_t *lbl_off = lv_label_create(btn_bit_off);
    lv_label_set_text(lbl_off, "Turn router off");
    lv_obj_set_style_text_font(lbl_off, &lv_font_montserrat_18, 0);
    lv_obj_center(lbl_off);
    lv_obj_add_event_cb(btn_bit_off, [](lv_event_t *e) { RouterControl::turnOff(); }, LV_EVENT_CLICKED, nullptr);

    createText(box,
               "1. Unplug the router and change the bit.\n"
               "2. Set Z zero again with the new bit. Leave X and Y alone.\n"
               "3. Tap \"Next file\" on the Status tab.",
               &lv_font_montserrat_20, UITheme::TEXT_LIGHT, 0, 140, 670);

    createButton(box, "Close", UITheme::BG_BUTTON, 200, LV_ALIGN_BOTTOM_LEFT, 0, [](lv_event_t *e) {
        lv_obj_delete(bit_dialog);
        bit_dialog = nullptr;
    });
    createButton(box, "Set Z zero " LV_SYMBOL_RIGHT, UITheme::BTN_PLAY, 220, LV_ALIGN_BOTTOM_RIGHT, 0, [](lv_event_t *e) {
        lv_obj_delete(bit_dialog);
        bit_dialog = nullptr;
        lv_obj_t *tabview = UITabs::getTabview();
        if (tabview) lv_tabview_set_active(tabview, 1, LV_ANIM_OFF);  // Control
    });
    refreshBitChange();
}

void JobScreen::refreshBitChange() {
    if (!bit_dialog) return;
    static int last_key = -1;
    RouterControl::State state = RouterControl::state();
    int key = state * 2 + (RouterControl::isMeasured() ? 1 : 0);
    if (key == last_key && lv_label_get_text(lbl_bit_router)[0]) return;
    last_key = key;

    const char *text = "Checking whether the router is off...";
    lv_color_t color = UITheme::UI_WARNING;
    if (state == RouterControl::STATE_ON) {
        text = LV_SYMBOL_WARNING " The router is ON";
        color = UITheme::STATE_ALARM;
    } else if (state == RouterControl::STATE_OFF && RouterControl::isMeasured()) {
        text = LV_SYMBOL_OK " The router output is off";
        color = UITheme::UI_SUCCESS;
    } else if (state == RouterControl::STATE_NOT_USED) {
        text = "Make sure the router is off";
    }
    lv_label_set_text(lbl_bit_router, text);
    lv_obj_set_style_text_color(lbl_bit_router, color, 0);
    if (state == RouterControl::STATE_ON) lv_obj_clear_flag(btn_bit_off, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(btn_bit_off, LV_OBJ_FLAG_HIDDEN);
}

void JobScreen::update() {
    if (reading && millis() - read_started_ms > READ_TIMEOUT_MS) {
        Serial.println("[Job] No answer when reading the file");
        finishReading(false);
    }
    trackJob();
    refreshButtons();
    refreshBitChange();
}
