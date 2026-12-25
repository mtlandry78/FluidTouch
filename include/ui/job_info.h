#ifndef UI_JOB_INFO_H
#define UI_JOB_INFO_H

#include <stdint.h>

// What a G-code file says about itself, in comments near its start:
//   (BIT: 1/4 in flat end mill)
//   (SIZE: X 0.000 to 698.500, Y 0.000 to 317.500, Z -19.050 to 5.000 mm)
//   (TIME: 00:14:30)
//   (FILE: 1 of 2)
//   (NEXT: shelf-2.nc)          file to run after changing the bit
//   (NEXTBIT: 1/8 in ball nose)
//   (TRACE: shelf-trace.nc)     traces the outline with the router off
// NEXT and TRACE name files in the same folder. Every line is optional.
struct JobInfo {
    char bit[72];
    bool has_size;
    float min[3];  // X, Y, Z in mm, relative to the work zero
    float max[3];
    uint32_t seconds;  // 0 = not given
    int file_number;   // 0 = not given
    int file_count;
    char next[72];
    char next_bit[72];
    char trace[72];
    int output_on;  // First user output the file switches on (M62/M64 P<n>), or -1

    void clear();
    void parseLine(const char *line);
    bool hasDetails() const;

    // Total time of a running file, or 0 when nothing is known yet. Time spent
    // paused is added as it is, not scaled up. `planned_s` is the file's own
    // TIME (0 = none); it counts most at the start, when the percentage says little.
    static uint32_t estimateTotal(uint32_t elapsed_s, uint32_t paused_s, float percent, uint32_t planned_s);
};

#endif // UI_JOB_INFO_H
