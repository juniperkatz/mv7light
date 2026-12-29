// mv7light: turn the Shure MV7+ light off or on without Shure's software.
// Build: clang -O2 -Wall -o mv7light mv7light.c -framework IOKit -framework CoreFoundation
// Use:   mv7light status | off | on
//
// "off" saves the current light settings before it changes them, and "on" restores them.
// Add --wait to keep trying for up to 60 seconds. The LaunchAgent uses it, because the
// mic may need a moment after login or after it is plugged in.
//
// The program writes only the four light settings listed below. The message format
// comes from two public projects, uno432/motive-fix (docs/PROTOCOL.md) and
// omacom/omarchy pull request 22443.

#include <IOKit/hid/IOHIDLib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xpc/xpc.h>

enum { VENDOR = 0x14ED, PRODUCT = 0x1019, REPORT = 64 };
enum { GET = 0x01, SET = 0x02, VALUE = 0x03, DONE = 0x09 };

// Light settings, each at address 01 0C 00 xx.
enum {
    BRIGHTNESS = 0x42,  // 3 low, 4 medium, 5 high, 6 max
    COLOR      = 0xA2,  // 00 RR GG BB, used in solid mode with a custom theme
    BEHAVIOR   = 0xA4,  // 0 live meter, 1 pulsing, 2 solid
    THEME      = 0xA5,  // 0 Shure green, 1 custom color
};

static IOHIDDeviceRef mic;
static uint8_t inbuf[REPORT], reply[REPORT], seq;
static int waiting_op, waiting_addr, got;

static uint16_t crc16(const uint8_t *p, int n) {
    uint16_t c = 0;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1;
    }
    return c;
}

static void on_report(void *ctx, IOReturn r, void *s, IOHIDReportType t, uint32_t id,
                      uint8_t *b, CFIndex len) {
    if (r || len < 15 || b[0] != 1 || b[2] != 0x11 || b[3] != 0x22) return;
    int n = b[1];
    if (n < 12 || n + 2 > len) return;
    if (crc16(b + 2, n - 2) != (b[n] << 8 | b[n + 1])) return;
    if (b[10] != waiting_op) return;
    if (waiting_op == VALUE && (b[12] != 0x01 || b[13] != 0x0C || b[15] != waiting_addr)) return;
    memcpy(reply, b, len < REPORT ? len : REPORT);
    got = 1;
}

static int send_msg(int flag, const uint8_t *body, int n) {
    uint8_t p[REPORT] = {1, n + 10, 0x11, 0x22, seq++, flag, 0x08, n + 2, 0x70, n + 2};
    memcpy(p + 10, body, n);
    uint16_t c = crc16(p + 2, n + 8);
    p[10 + n] = c >> 8;
    p[11 + n] = c & 0xFF;
    return IOHIDDeviceSetReport(mic, kIOHIDReportTypeOutput, 1, p, REPORT) == kIOReturnSuccess;
}

static int wait_for_reply(void) {
    CFAbsoluteTime end = CFAbsoluteTimeGetCurrent() + 1.0;
    while (!got && CFAbsoluteTimeGetCurrent() < end)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
    return got;
}

static int get(int addr, uint8_t *v, int n) {
    uint8_t m[] = {GET, 0x02, 0x01, 0x0C, 0x00, addr};
    for (int tries = 0; tries < 3; tries++) {
        got = 0; waiting_op = VALUE; waiting_addr = addr;
        if (send_msg(3, m, sizeof m) && wait_for_reply()) {
            memcpy(v, reply + 16, n);
            return 1;
        }
    }
    return 0;
}

// Writes a value, then reads it back. Returns 1 only if the mic reports the new value.
static int set(int addr, const uint8_t *v, int n) {
    uint8_t m[10] = {SET, 0x02, 0x01, 0x0C, 0x00, addr}, ask[] = {GET, 0, 0}, now[4];
    memcpy(m + 6, v, n);
    got = 0; waiting_op = DONE;
    if (!send_msg(0, m, 6 + n) || !send_msg(3, ask, sizeof ask)) return 0;
    wait_for_reply();
    return get(addr, now, n) && !memcmp(now, v, n);
}

static int set1(int addr, uint8_t v) { return set(addr, &v, 1); }

typedef struct { uint8_t behavior, brightness, theme, color[4]; } Light;

static const Light OFF = {2, 3, 1, {0, 0, 0, 0}};
static const Light DEFAULT = {0, 4, 0, {0, 0xB2, 0xFF, 0x33}};

static int read_light(Light *l) {
    return get(BEHAVIOR, &l->behavior, 1) && get(BRIGHTNESS, &l->brightness, 1) &&
           get(THEME, &l->theme, 1) && get(COLOR, l->color, 4);
}

static int write_light(const Light *l) {
    return set(COLOR, l->color, 4) && set1(THEME, l->theme) &&
           set1(BRIGHTNESS, l->brightness) && set1(BEHAVIOR, l->behavior);
}

static int is_off(const Light *l) {
    return l->behavior == OFF.behavior && l->theme == OFF.theme &&
           !memcmp(l->color, OFF.color, 4);
}

static void print_light(const Light *l) {
    printf("light %s (behavior %d, brightness %d, theme %d, color %02x%02x%02x)\n",
           is_off(l) ? "off" : "on", l->behavior, l->brightness, l->theme,
           l->color[1], l->color[2], l->color[3]);
}

// The saved settings live in ~/Library/Application Support/mv7light/saved.
static FILE *open_saved(const char *mode) {
    const char *home = getenv("HOME");
    char path[1024];
    if (!home) return NULL;
    snprintf(path, sizeof path, "%s/Library/Application Support/mv7light", home);
    if (*mode == 'w') mkdir(path, 0755);
    strlcat(path, "/saved", sizeof path);
    return fopen(path, mode);
}

static int save(const Light *l) {
    FILE *f = open_saved("w");
    if (!f) return 0;
    int ok = fprintf(f, "%d %d %d %02x%02x%02x\n", l->behavior, l->brightness, l->theme,
                     l->color[1], l->color[2], l->color[3]) > 0;
    return fclose(f) == 0 && ok;
}

static Light load(void) {
    Light l = DEFAULT;
    unsigned b, br, t, r, g, bl;
    FILE *f = open_saved("r");
    if (!f) return l;
    if (fscanf(f, "%u %u %u %2x%2x%2x", &b, &br, &t, &r, &g, &bl) == 6 &&
        b <= 2 && br >= 3 && br <= 6 && t <= 1)
        l = (Light){b, br, t, {0, r, g, bl}};
    fclose(f);
    return l;
}

// Returns the number of MV7+ mics attached and stores the mic if there is exactly one.
static long find_mic(void) {
    IOHIDManagerRef mgr = IOHIDManagerCreate(NULL, 0);
    int vid = VENDOR, pid = PRODUCT;
    const void *k[] = {CFSTR(kIOHIDVendorIDKey), CFSTR(kIOHIDProductIDKey)};
    const void *v[] = {CFNumberCreate(NULL, kCFNumberIntType, &vid),
                       CFNumberCreate(NULL, kCFNumberIntType, &pid)};
    IOHIDManagerSetDeviceMatching(mgr, CFDictionaryCreate(NULL, k, v, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    CFSetRef found = IOHIDManagerCopyDevices(mgr);
    long n = found ? CFSetGetCount(found) : 0;
    if (n == 1) {
        CFSetGetValues(found, (const void **)&mic);
        CFRetain(mic);
    }
    if (found) CFRelease(found);
    CFRelease(mgr);
    return n;
}

// Tries the command once. Returns NULL if it worked, or the reason it did not.
static const char *attempt(const char *cmd) {
    static int saved;  // A retry must not save settings that a failed try half changed.
    long n = find_mic();
    if (n == 0) return "No Shure MV7+ found.";
    if (n > 1) return "More than one MV7+ found. Unplug all but one.";
    const char *error = NULL;
    Light now;
    if (IOHIDDeviceOpen(mic, kIOHIDOptionsTypeNone)) {
        CFRelease(mic);
        return "Could not open the mic.";
    }
    IOHIDDeviceRegisterInputReportCallback(mic, inbuf, REPORT, on_report, NULL);
    IOHIDDeviceScheduleWithRunLoop(mic, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);

    if (!read_light(&now)) {
        error = "The mic did not answer.";
    } else if (!strcmp(cmd, "off")) {
        if (!is_off(&now) && !saved) {
            if (save(&now)) saved = 1;
            else error = "Could not save the current settings, so nothing was changed.";
        }
        if (!error && !write_light(&OFF)) error = "The mic did not confirm a setting.";
    } else if (!strcmp(cmd, "on") && is_off(&now)) {
        Light l = load();
        if (!write_light(&l)) error = "The mic did not confirm a setting.";
    }
    if (!error && !read_light(&now)) error = "The mic did not answer.";
    if (!error) print_light(&now);

    IOHIDDeviceUnscheduleFromRunLoop(mic, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    IOHIDDeviceClose(mic, kIOHIDOptionsTypeNone);
    CFRelease(mic);
    return error;
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "";
    int wait = argc == 3 && !strcmp(argv[2], "--wait");
    if ((strcmp(cmd, "status") && strcmp(cmd, "off") && strcmp(cmd, "on")) ||
        argc > 3 || (argc == 3 && !wait)) {
        fprintf(stderr, "usage: mv7light status | off | on [--wait]\n");
        return 2;
    }
    // launchd starts the program again and again until it takes the plug-in event.
    if (wait)
        xpc_set_event_stream_handler("com.apple.iokit.matching",
            dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^(xpc_object_t e) { (void)e; });

    CFAbsoluteTime end = CFAbsoluteTimeGetCurrent() + (wait ? 60 : 0);
    const char *error;
    while ((error = attempt(cmd)) && CFAbsoluteTimeGetCurrent() < end) sleep(1);
    if (error) fprintf(stderr, "%s\n", error);
    if (wait) sleep(1);
    return error != NULL;
}
