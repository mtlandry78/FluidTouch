#ifndef UI_JOB_SCREEN_H
#define UI_JOB_SCREEN_H

#include <lvgl.h>
#include <stdint.h>
#include "ui/job_info.h"

// Shows the details of a file before it runs, starts it, and guides the bit
// change when the file names a next one.
class JobScreen {
public:
    static void open(const char *path);
    static void update();  // Every 250 ms while connected

    // The next file after a finished one, waiting for its bit
    static bool hasNext() { return next_path[0] != '\0'; }
    static void openNext();

    // Planned run time of the file started here, or 0 when unknown
    static uint32_t plannedSeconds() { return tracking && !tracking_trace ? info.seconds : 0; }

private:
    static void close();
    static void show();         // Build the dialog
    static void showDetails();  // Fill it in once the file has been read
    static void refreshButtons();
    static void finishReading(bool ok);
    static void handleLine(const char *line);
    static void start(bool trace);
    static void trackJob();
    static void showBitChange();
    static void refreshBitChange();
    static void addRow(const char *name, const char *value, int y);

    static char path[256];
    static JobInfo info;
    static bool reading;
    static uint32_t read_started_ms;

    static lv_obj_t *dialog;
    static lv_obj_t *content;
    static lv_obj_t *lbl_note;
    static lv_obj_t *btn_start;
    static lv_obj_t *lbl_start;
    static lv_obj_t *btn_trace;

    // Job started from this screen
    static bool tracking;
    static bool tracking_trace;
    static bool job_seen;
    static uint32_t job_started_ms;
    static uint32_t job_faults;

    static char next_path[256];
    static char next_bit[72];
    static float last_z_offset;  // Work Z zero of the previous bit

    static lv_obj_t *bit_dialog;
    static lv_obj_t *lbl_bit_router;
    static lv_obj_t *btn_bit_off;
};

#endif // UI_JOB_SCREEN_H
