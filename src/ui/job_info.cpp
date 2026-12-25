#include "ui/job_info.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void JobInfo::clear() {
    memset(this, 0, sizeof(*this));
    output_on = -1;
}

bool JobInfo::hasDetails() const {
    return bit[0] || has_size || seconds || file_number;
}

uint32_t JobInfo::estimateTotal(uint32_t elapsed_s, uint32_t paused_s, float percent, uint32_t planned_s) {
    if (paused_s > elapsed_s) paused_s = elapsed_s;
    float running = (float)(elapsed_s - paused_s);
    float done = percent > 100.0f ? 1.0f : percent / 100.0f;
    float total;
    if (done > 0.001f) {
        total = running / done;
        if (planned_s) total = total * done + planned_s * (1.0f - done);
    } else if (planned_s) {
        total = (float)planned_s;
    } else {
        return 0;
    }
    if (total < running) total = running;
    return paused_s + (uint32_t)total;
}

// Text of a "(KEY: text)" comment. Returns false if the line is something else.
static bool commentValue(const char *line, const char *key, char *out, size_t size) {
    size_t key_len = strlen(key);
    if (line[0] != '(' || strncmp(line + 1, key, key_len) != 0 || line[1 + key_len] != ':') return false;
    const char *start = line + key_len + 2;
    while (*start == ' ') start++;
    const char *end = strrchr(start, ')');
    if (!end) end = start + strlen(start);
    size_t len = end - start;
    if (len >= size) len = size - 1;
    memcpy(out, start, len);
    out[len] = '\0';
    return true;
}

// The names end up in a command to FluidNC, so take plain file names only
static void keepFileName(char *name) {
    if (strpbrk(name, "/\\=,\r\n") || strcmp(name, "..") == 0) name[0] = '\0';
}

void JobInfo::parseLine(const char *line) {
    char value[100];
    if (line[0] == '(') {
        if (commentValue(line, "BIT", bit, sizeof(bit)) ||
            commentValue(line, "NEXTBIT", next_bit, sizeof(next_bit))) {
            return;
        }
        if (commentValue(line, "NEXT", next, sizeof(next))) {
            keepFileName(next);
        } else if (commentValue(line, "TRACE", trace, sizeof(trace))) {
            keepFileName(trace);
        } else if (commentValue(line, "SIZE", value, sizeof(value))) {
            has_size = sscanf(value, "X %f to %f, Y %f to %f, Z %f to %f mm",
                              &min[0], &max[0], &min[1], &max[1], &min[2], &max[2]) == 6;
        } else if (commentValue(line, "TIME", value, sizeof(value))) {
            unsigned h, m, s;
            if (sscanf(value, "%u:%u:%u", &h, &m, &s) == 3) seconds = h * 3600 + m * 60 + s;
        } else if (commentValue(line, "FILE", value, sizeof(value))) {
            if (sscanf(value, "%d of %d", &file_number, &file_count) != 2) file_number = file_count = 0;
        }
        return;
    }
    if (output_on >= 0 || line[0] == ';') return;

    // First output switched on: M62 or M64 with P<n>, outside comments
    bool on = false;
    int number = -1;
    for (const char *p = line; *p && *p != ';'; p++) {
        if (*p == '(') {
            p = strchr(p, ')');
            if (!p) break;
        } else if (*p == 'M' || *p == 'm') {
            int code = atoi(p + 1);
            if (code == 62 || code == 64) on = true;
        } else if (*p == 'P' || *p == 'p') {
            number = atoi(p + 1);
        }
    }
    if (on) output_on = number;
}
