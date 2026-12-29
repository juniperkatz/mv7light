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
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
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
static int waiting_op, waiting_addr, waiting_len, got;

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
    // The value sits between the address, which ends at byte 15, and the checksum at byte n.
    if (waiting_op == VALUE && (n - 16 < waiting_len || b[12] != 0x01 || b[13] != 0x0C ||
                                b[14] != 0x00 || b[15] != waiting_addr)) return;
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
        got = 0; waiting_op = VALUE; waiting_addr = addr; waiting_len = n;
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
    // The mic drops a message that arrives while it is busy, so try up to three times.
    for (int tries = 0; tries < 3; tries++) {
        got = 0; waiting_op = DONE;
        if (!send_msg(0, m, 6 + n) || !send_msg(3, ask, sizeof ask)) return 0;
        wait_for_reply();
        if (!get(addr, now, n)) return 0;
        if (!memcmp(now, v, n)) return 1;
    }
    return 0;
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

static int same(const Light *a, const Light *b) { return !memcmp(a, b, sizeof *a); }

// Files live in ~/Library/Application Support/mv7light. "saved" holds the settings to
// restore. The word "pending" at its end means a change started and did not finish, as
// when the mic is unplugged halfway. The mic's settings are then a mixture, so the next
// run must not save them.
static int path_to(const char *name, char *path, size_t size) {
    const char *home = getenv("HOME");
    if (!home) return 0;
    snprintf(path, size, "%s/Library/Application Support/mv7light", home);
    mkdir(path, 0755);
    return strlcat(path, "/", size) < size && strlcat(path, name, size) < size;
}

static int save(const Light *l, int pending) {
    char path[1024], temp[1024];
    if (!path_to("saved", path, sizeof path) || !path_to("saved.new", temp, sizeof temp)) return 0;
    FILE *f = fopen(temp, "w");
    if (!f) return 0;
    int ok = fprintf(f, "%d %d %d %02x%02x%02x%s\n", l->behavior, l->brightness, l->theme,
                     l->color[1], l->color[2], l->color[3], pending ? " pending" : "") > 0;
    return fclose(f) == 0 && ok && rename(temp, path) == 0;
}

// Reads the saved settings, or uses Shure's defaults if there are none.
static Light load(int *pending) {
    Light l = DEFAULT;
    unsigned b, br, t, r, g, bl;
    char path[1024], word[16] = "";
    *pending = 0;
    FILE *f = path_to("saved", path, sizeof path) ? fopen(path, "r") : NULL;
    if (!f) return l;
    if (fscanf(f, "%u %u %u %2x%2x%2x %15s", &b, &br, &t, &r, &g, &bl, word) >= 6 &&
        b <= 2 && br >= 3 && br <= 6 && t <= 1) {
        l = (Light){b, br, t, {0, r, g, bl}};
        *pending = !strcmp(word, "pending");
    }
    fclose(f);
    return l;
}

// Turns the light off or on. Returns NULL if it worked, or the reason it did not.
static const char *change(int off, const Light *now) {
    int pending;
    Light keep = load(&pending);
    if (off) {
        if (!pending && same(now, &OFF)) return NULL;
        if (!pending && !is_off(now)) keep = *now;
    } else if (!pending && !is_off(now)) {
        return NULL;
    }
    if (!save(&keep, 1)) return "Could not save the current settings, so nothing was changed.";
    if (!write_light(off ? &OFF : &keep)) return "The mic did not confirm a setting.";
    return save(&keep, 0) ? NULL : "The light changed, but the settings file could not be updated.";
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
    long n = find_mic();
    if (n == 0) return "No Shure MV7+ found. Check that it is connected by USB.";
    if (n > 1) return "More than one MV7+ found. Unplug all but one.";
    const char *error = NULL;
    Light now;
    if (IOHIDDeviceOpen(mic, kIOHIDOptionsTypeNone)) {
        CFRelease(mic);
        return "Could not open the mic. Quit any Shure software and try again.";
    }
    IOHIDDeviceRegisterInputReportCallback(mic, inbuf, REPORT, on_report, NULL);
    IOHIDDeviceScheduleWithRunLoop(mic, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);

    if (!read_light(&now)) error = "The mic did not answer.";
    else if (strcmp(cmd, "status")) error = change(!strcmp(cmd, "off"), &now);
    if (!error && !read_light(&now)) error = "The mic did not answer.";
    if (!error) print_light(&now);

    IOHIDDeviceUnscheduleFromRunLoop(mic, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    IOHIDDeviceClose(mic, kIOHIDOptionsTypeNone);
    CFRelease(mic);
    return error;
}

// Lets one copy of the program talk to the mic at a time. Two at once would take each
// other's replies.
static const char *attempt_alone(const char *cmd) {
    char path[1024];
    int fd = path_to("lock", path, sizeof path) ? open(path, O_CREAT | O_RDWR, 0644) : -1;
    if (fd < 0) return "Could not write to ~/Library/Application Support/mv7light.";
    flock(fd, LOCK_EX);
    const char *error = attempt(cmd);
    close(fd);
    return error;
}

static void usage(FILE *f) {
    fprintf(f, "Turns the light on a Shure MV7+ microphone off or on.\n\n"
               "  mv7light off      turn the light off\n"
               "  mv7light on       bring back the light as it was\n"
               "  mv7light status   show the current setting\n\n"
               "Add --wait to keep trying for up to 60 seconds.\n");
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "";
    int wait = argc == 3 && !strcmp(argv[2], "--wait");
    if (!strcmp(cmd, "--help") || !strcmp(cmd, "-h") || !strcmp(cmd, "help")) {
        usage(stdout);
        return 0;
    }
    if ((strcmp(cmd, "status") && strcmp(cmd, "off") && strcmp(cmd, "on")) ||
        argc > 3 || (argc == 3 && !wait)) {
        usage(stderr);
        return 2;
    }
    if (!wait) {
        const char *error = attempt_alone(cmd);
        if (error) fprintf(stderr, "%s\n", error);
        return error != NULL;
    }

    // launchd starts the program again and again until it takes the plug-in event. An
    // event that arrives while the program runs means the mic was plugged in again, so
    // the program repeats the command.
    static atomic_int plugged;
    xpc_set_event_stream_handler("com.apple.iokit.matching",
        dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0),
        ^(xpc_object_t e) { (void)e; atomic_fetch_add(&plugged, 1); });
    sleep(1);

    const char *error;
    int seen;
    do {
        seen = atomic_load(&plugged);
        CFAbsoluteTime end = CFAbsoluteTimeGetCurrent() + 60;
        while ((error = attempt_alone(cmd)) && CFAbsoluteTimeGetCurrent() < end) sleep(1);
        sleep(1);
    } while (atomic_load(&plugged) != seen);
    if (error) fprintf(stderr, "%s\n", error);
    return error != NULL;
}
