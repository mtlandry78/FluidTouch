// Units (mm / inches / feet and inches) and the job details read from G-code
// comments.
//
//   sim\build\units_test.exe
//
// Exits 0 if every case passes.

#include <Arduino.h>
#include <Preferences.h>
#include <filesystem>
#include <math.h>
#include <string>

#include "network/router_control.h"
#include "ui/job_info.h"
#include "ui/units.h"

static std::string g_data_dir;
namespace sim {
int g_argc = 0;
char **g_argv = nullptr;
void shutdown() { exit(0); }
const char *dataDir() { return g_data_dir.c_str(); }
}  // namespace sim

static int failures = 0;

static void check(bool ok, const std::string &what) {
    if (!ok) {
        printf("FAIL: %s\n", what.c_str());
        failures++;
    }
}

static void use(Units::Mode mode) {
    Units::save(mode);
    Units::load();
}

static void shows(float mm, const char *expected, int decimals = 3) {
    char buf[24];
    Units::format(buf, sizeof(buf), mm, decimals);
    check(strcmp(buf, expected) == 0, String(mm, 4).c_str() + std::string(" mm shows ") + buf + ", not " + expected);
}

static void reads(const char *text, float expected) {
    float mm = NAN;
    bool ok = Units::parse(text, &mm);
    check(ok && fabsf(mm - expected) < 0.001f, std::string(text) + " reads as " + std::to_string(mm));
}

static void refuses(const char *text) {
    float mm;
    check(!Units::parse(text, &mm), std::string("accepted \"") + text + "\"");
}

static void testUnits() {
    use(Units::MM);
    shows(123.4567f, "123.457");
    reads("-12.5", -12.5f);
    refuses("12'");
    refuses("");
    refuses("-");
    refuses("1e3");
    refuses("1.2.3");

    use(Units::INCHES);
    shows(25.4f, "1.000\"");
    shows(-2438.4f, "-96.000\"");
    reads("99.5\"", 2527.3f);

    use(Units::FEET_INCHES);
    shows(0, "0.000\"");
    shows(-0.0001f, "0.000\"");  // No "-0.000"
    shows(79.375f, "3.125\"");
    shows(-2517.775f, "-8' 3.125\"");
    shows(304.8f, "1' 0.000\"");
    shows(304.795f, "1' 0.000\"");  // 11.9998" rounds up to the next foot
    shows(609.55f, "2' 0.00\"", 2);
    reads("3", 76.2f);
    reads("3 1/2", 88.9f);
    reads("1/16\"", 1.5875f);
    reads("8'", 2438.4f);
    reads("8' 3 1/2\"", 2527.3f);
    reads("8'3.5", 2527.3f);
    reads("-8' 3\"", -2514.6f);  // The sign is for the whole length
    refuses("8' x");
    refuses("8' 3' 2");
    refuses("3 1");
    refuses("1/0");
    refuses("3\" 4");

    // What is shown can be read back
    char buf[24];
    for (float mm = -3000; mm < 3000; mm += 7.77f) {
        float back = 0;
        check(Units::parse(Units::format(buf, sizeof(buf), mm), &back) && fabsf(back - mm) < 0.02f,
              std::string("round trip of ") + buf);
    }

    check(strcmp(Units::formatStep(buf, sizeof(buf), 304.8f), "1'") == 0, "step 1'");
    check(strcmp(Units::formatStep(buf, sizeof(buf), 25.4f), "1\"") == 0, "step 1\"");
    check(strcmp(Units::formatStep(buf, sizeof(buf), 1.5875f), "1/16\"") == 0, "step 1/16\"");
    check(strcmp(Units::formatStep(buf, sizeof(buf), 0.254f), ".01\"") == 0, "step .01\"");
    check(strcmp(Units::formatFeedWithUnit(buf, sizeof(buf), 3000), "118 in/min") == 0, "feed 118 in/min");
}

static void entry(float mm, const char *expected) {
    char buf[32];
    Units::formatEntry(buf, sizeof(buf), mm);
    check(strcmp(buf, expected) == 0, std::to_string(mm) + " mm in a field is " + buf + ", not " + expected);
    float back = -1;
    check(Units::parse(buf, &back) && fabsf(back - mm) < 0.002f, std::string("field round trip of ") + buf);
    float same = mm;
    check(Units::readEntry(buf, &same) && same == mm, std::string("unedited field changed ") + buf);
}

static void testEntries() {
    char buf[32];
    float mm;
    int feed;

    use(Units::MM);
    entry(10, "10");
    entry(0, "0");
    entry(19.05f, "19.05");
    entry(100, "100");
    feed = 3000;
    check(Units::readFeedEntry("2500", &feed) && feed == 2500, "mm feed");

    use(Units::INCHES);
    entry(6.35f, "0.25\"");
    entry(1.5875f, "0.0625\"");
    entry(304.8f, "12\"");

    use(Units::FEET_INCHES);
    entry(0, "0\"");
    entry(6.35f, "1/4\"");
    entry(12.7f, "1/2\"");
    entry(1.5875f, "1/16\"");
    entry(4.7625f, "3/16\"");
    entry(38.1f, "1 1/2\"");
    entry(304.8f, "1'");
    entry(304.799f, "1'");
    entry(457.2f, "1' 6\"");
    entry(466.725f, "1' 6 3/8\"");
    entry(311.15f, "1' 1/4\"");
    entry(10, "0.3937\"");
    entry(0.0254f, "0.001\"");
    for (float v = 0; v < 1300; v += 0.77f) {
        float same = v, back = -1;
        Units::formatEntry(buf, sizeof(buf), v);
        check(Units::readEntry(buf, &same) && same == v, std::string("unedited ") + buf);
        check(Units::parse(buf, &back) && fabsf(back - v) < 0.002f, std::string("field round trip of ") + buf);
    }
    mm = 10;
    check(Units::readEntry("3/8", &mm) && fabsf(mm - 9.525f) < 0.001f, "edited field");
    for (const char *bad : {"", " ", "-1", "abc", "1/0", "1,2"}) {
        mm = 10;
        check(!Units::readEntry(bad, &mm) && mm == 10, std::string("field accepted ") + bad);
    }

    // Feed rates: a saved 3000 mm/min stays 3000 until it is edited
    check(strcmp(Units::formatFeedEntry(buf, sizeof(buf), 3000), "118.1") == 0, "feed field");
    feed = 3000;
    check(Units::readFeedEntry("118.1", &feed) && feed == 3000, "unedited feed");
    check(Units::readFeedEntry("100", &feed) && feed == 2540, "100 in/min");
    check(strcmp(Units::formatFeedEntry(buf, sizeof(buf), feed), "100") == 0, "100 in/min shown again");
    for (int tenths = 4; tenths < 4000; tenths++) {
        char typed[16];
        snprintf(typed, sizeof(typed), tenths % 10 ? "%d.%d" : "%d", tenths / 10, tenths % 10);
        feed = 1;
        check(Units::readFeedEntry(typed, &feed) && strcmp(Units::formatFeedEntry(buf, sizeof(buf), feed), typed) == 0,
              std::string("feed typed ") + typed + " shown as " + buf);
    }
    for (const char *bad : {"", "-5", "1/2", "fast"}) {
        check(!Units::readFeedEntry(bad, &feed), std::string("feed accepted ") + bad);
    }

    // Jog step lists
    float steps[5];
    const char *error = nullptr;
    check(Units::parseStepList("1', 1, 1/4, 1/16, .01", steps, 5, &error) == 5 && fabsf(steps[0] - 304.8f) < 0.001f &&
          fabsf(steps[3] - 1.5875f) < 0.0001f && fabsf(steps[4] - 0.254f) < 0.0001f, "inch steps");
    check(Units::parseStepList("1 1/2\",.001,", steps, 5, &error) == 2 && fabsf(steps[0] - 38.1f) < 0.001f, "short list");
    for (const char *bad : {"", " , ", "1,2,3,4,5,6", "1,x", "0", "1,-1", "99'"}) {
        error = nullptr;
        check(Units::parseStepList(bad, steps, 5, &error) == 0 && error, std::string("list accepted ") + bad);
    }
    use(Units::MM);
    check(Units::parseStepList("100,50,10,1,0.1", steps, 5, &error) == 5 && steps[0] == 100 && fabsf(steps[4] - 0.1f) < 1e-6f, "mm steps");
    check(Units::parseStepList("0.01", steps, 5, &error) == 1, "smallest mm step");
    check(Units::parseStepList("1/4", steps, 5, &error) == 0, "no fractions in mm");

    use(Units::FEET_INCHES);
    check(strcmp(Units::formatStep(buf, sizeof(buf), 609.6f), "2'") == 0, "step 2'");
    check(strcmp(Units::formatStep(buf, sizeof(buf), 4.7625f), "3/16\"") == 0, "step 3/16");
    check(strcmp(Units::formatStep(buf, sizeof(buf), 0.0254f), ".001\"") == 0, "step .001");
    check(strcmp(Units::formatStep(buf, sizeof(buf), 38.1f), "1.5\"") == 0, "step 1.5");
}

static void testJobInfo() {
    JobInfo info;
    info.clear();
    check(!info.hasDetails(), "no details at first");
    for (const char *line : {"(shelf)", "(BIT: 1/4 in (6.35 mm) flat end mill)",
                             "(SIZE: X 0.000 to 698.500, Y -1.500 to 317.500, Z -19.050 to 5.000 mm)",
                             "(TIME: 01:14:30)", "(FILE: 1 of 2)", "(NEXT: shelf-2.nc)", "(NEXTBIT: 1/8 in ball nose)",
                             "(TRACE: ../secret.nc)", "(M62 P5 in a comment)", "G21 G90", "M62 P1 ; on", "M62 P3"}) {
        info.parseLine(line);
    }
    check(strcmp(info.bit, "1/4 in (6.35 mm) flat end mill") == 0, "bit");
    check(info.has_size && info.max[0] == 698.5f && info.min[1] == -1.5f && info.min[2] == -19.05f, "size");
    check(info.seconds == 4470, "time");
    check(info.file_number == 1 && info.file_count == 2, "file number");
    check(strcmp(info.next, "shelf-2.nc") == 0, "next file");
    check(strcmp(info.next_bit, "1/8 in ball nose") == 0, "next bit");
    check(info.trace[0] == '\0', "a path as a file name is refused");
    check(info.output_on == 1, "first output switched on");

    info.clear();
    info.parseLine("(SIZE: X nonsense)");
    info.parseLine("M620 P4");
    check(!info.has_size && info.output_on == -1, "nonsense is ignored");
}

static void testEstimate() {
    check(JobInfo::estimateTotal(5, 5, 0, 0) == 0, "no estimate while paused at the start");
    check(JobInfo::estimateTotal(120, 120, 0.05f, 870) == 990, "planned time plus the pause");
    check(JobInfo::estimateTotal(160, 60, 50, 0) == 260, "a pause is not scaled up");
    check(JobInfo::estimateTotal(100, 0, 50, 0) == 200, "no pause");
    check(JobInfo::estimateTotal(100, 0, 50, 300) == 250, "halfway between planned and measured");
    check(JobInfo::estimateTotal(400, 0, 100, 300) == 400, "done");
    check(JobInfo::estimateTotal(400, 0, 1, 100) >= 400, "never less than the time already run");
    check(JobInfo::estimateTotal(10, 20, 50, 0) == 10, "more pause than time");
}

static void testRouterLines() {
    int number, gpio;
    bool low, high;
    check(RouterControl::parseOutputLine("[MSG:INFO: User Digital Output: 0 on Pin:gpio.26]", &number, &gpio, &low) &&
          number == 0 && gpio == 26 && !low, "output line");
    check(RouterControl::parseOutputLine("[MSG:INFO: User Digital Output: 3 on Pin:gpio.4:low]", &number, &gpio, &low) &&
          number == 3 && gpio == 4 && low, "active-low output line");
    check(RouterControl::parseOutputLine("[MSG:INFO: User Digital Output: 1 on Pin:I2SO.5]", &number, &gpio, &low) &&
          gpio == -1, "output on a shift register");
    check(!RouterControl::parseOutputLine("[MSG:INFO: User Analog Output: 0 on Pin:gpio.26]", &number, &gpio, &low),
          "analog output is not used");
    check(RouterControl::parseGpioLine("26 GPIO26 O67108864", 26, &high) && high, "GPIO high");
    check(RouterControl::parseGpioLine("26 GPIO26 O0", 26, &high) && !high, "GPIO low");
    check(!RouterControl::parseGpioLine("25 GPIO25 O0", 26, &high), "other GPIO");
    check(!RouterControl::parseGpioLine("26 GPIO26 I1", 26, &high), "GPIO input");
}

int main() {
    g_data_dir = (std::filesystem::temp_directory_path() / "fluidtouch_units_test").string();
    testUnits();
    testEntries();
    testJobInfo();
    testEstimate();
    testRouterLines();
    printf(failures ? "%d FAILED\n" : "All passed\n", failures);
    return failures ? 1 : 0;
}
