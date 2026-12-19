#include <errno.h>
#include <fcntl.h>
#include <mntent.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include "disc_hw.h"
#include "display.h"

#define BATTERY "/sys/class/power_supply/cw221X-bat/"
#define CARD "/tmp/sdcard"
#define USERDATA "/usr/data"

enum { INK = 0xf3f7fa, MUTED = 0x9fb8d0, BLUE = 0x79bcff, DIM = 0x3c546c, WARN = 0xffc674 };
enum page { POWER, STORAGE, CARD_ID, INTERNAL, MEMORY, SYSTEM, PAGES };
static const char *const titles[PAGES] = {
    "Battery", "SD card", "Card ID", "User data", "Memory", "System"
};

static void headline(const char *text, const char *caption) {
    int n = strlen(text);
    int scale = n <= 6 ? 7 : n <= 8 ? 6 : 4;
    screen_text(180, 122 - 7 * scale / 2, scale, INK, text);
    screen_text(180, 157, 2, BLUE, caption);
}

static void row(int index, const char *label, const char *value) {
    int y = 191 + index * 27;
    if (!value[0]) value = "--";
    screen_text(56 + 6 * strlen(label), y, 2, MUTED, label);
    screen_text(304 - 6 * strlen(value), y, 2, INK, value);
}

static int line(const char *path, char *out, int size) {
    FILE *f = fopen(path, "r");
    out[0] = 0;
    if (!f) return 0;
    int ok = fgets(out, size, f) != NULL;
    fclose(f);
    if (!ok) return 0;
    out[strcspn(out, "\r\n")] = 0;
    return out[0] != 0;
}

static void battery(void) {
    char buf[32], percent[12] = "--", status[24];
    int n, uv, temp;
    unsigned light;
    if (line(BATTERY "capacity", buf, sizeof buf) && sscanf(buf, "%d", &n) == 1 && n >= 0 && n <= 100)
        snprintf(percent, sizeof percent, "%d%%", n);
    line(BATTERY "status", status, sizeof status);
    headline(percent, !status[0] || !strcmp(status, "Unknown") ? "Charge level" : status);
    buf[0] = 0;
    if (!disc_hw_battery_voltage_uv(&uv) && uv > 0 && uv < 10000000)
        snprintf(buf, sizeof buf, "%.3f V", uv / 1000000.0);
    row(0, "Voltage", buf);
    buf[0] = 0;
    if (!disc_hw_battery_temperature_decic(&temp) && temp >= -999 && temp <= 999)
        snprintf(buf, sizeof buf, "%.1f C", temp / 10.0);
    row(1, "Temperature", buf);
    buf[0] = 0;
    if (!disc_hw_backlight_get(&light) && light <= 100) snprintf(buf, sizeof buf, "%u%%", light);
    row(2, "Brightness", buf);
}

/* A bare mountpoint reports the parent filesystem's space. Only sample an
 * actual mount, and use the same open directory across the statvfs call. */
struct volume {
    struct statvfs fs;
    char type[16];
    char source[64];
};

static int volume_at(const char *path, struct volume *v) {
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return 0;
    FILE *mounts = setmntent("/proc/self/mounts", "r");
    if (!mounts) { close(fd); return 0; }
    struct mntent *m;
    v->type[0] = 0;
    while ((m = getmntent(mounts))) {
        if (strcmp(path, m->mnt_dir)) continue;
        snprintf(v->type, sizeof v->type, "%.15s", m->mnt_type);
        snprintf(v->source, sizeof v->source, "%.63s", m->mnt_fsname);
    }
    endmntent(mounts);
    int mounted = v->type[0] && fstatvfs(fd, &v->fs) == 0;
    close(fd);
    return mounted && v->fs.f_blocks && v->fs.f_bfree <= v->fs.f_blocks &&
           v->fs.f_bavail <= v->fs.f_bfree;
}

static void space_row(int index, const char *label, double bytes) {
    static const char *const units[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    int unit = 0;
    while (bytes >= 1024 && unit < 4) { ++unit; bytes /= 1024; }
    char text[24];
    snprintf(text, sizeof text, unit == 0 ? "%.0f %s" : "%.2f %s", bytes, units[unit]);
    row(index, label, text);
}

static void storage(const char *path) {
    struct volume v;
    if (!volume_at(path, &v)) { headline("--", "Mount unavailable"); return; }
    const struct statvfs *s = &v.fs;
    double block = s->f_frsize ? s->f_frsize : s->f_bsize;
    uint64_t used = s->f_blocks - s->f_bfree;
    char value[16], detail[32];
    snprintf(value, sizeof value, "%.1f%%", 100.0 * used / s->f_blocks);
    snprintf(detail, sizeof detail, "Used   %.12s   %s", v.type, s->f_flag & ST_RDONLY ? "RO" : "RW");
    headline(value, detail);
    space_row(0, "Available", block * s->f_bavail);
    space_row(1, "Used", block * used);
    space_row(2, "Total", block * s->f_blocks);
}

static void card_id(void) {
    struct volume v;
    unsigned int slot;
    if (!volume_at(CARD, &v) || sscanf(v.source, "/dev/mmcblk%u", &slot) != 1) {
        headline("--", "Card ID unavailable");
        return;
    }
    const char *attrs[] = { "name", "date", "manfid", "oemid" };
    char text[4][16];
    for (unsigned i = 0; i < 4; ++i) {
        char path[96];
        snprintf(path, sizeof path, "/sys/block/mmcblk%u/device/%s", slot, attrs[i]);
        line(path, text[i], sizeof text[i]);
    }
    /* The SDK font does not contain a slash. MMC exposes dates as MM/YYYY. */
    char *slash = strchr(text[1], '/');
    if (slash) *slash = '-';
    headline(text[0][0] ? text[0] : "--", "Product code");
    row(0, "Made", text[1]);
    row(1, "Maker ID", text[2]);
    row(2, "OEM ID", text[3]);
}

struct ticks { uint64_t total, idle; };
static struct ticks previous;

static void cpu_usage(char *value, size_t size) {
    char text[256];
    unsigned long long user, nice, sys, idle, wait, irq, softirq, steal;
    if (!line("/proc/stat", text, sizeof text) ||
        sscanf(text, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &user, &nice, &sys,
               &idle, &wait, &irq, &softirq, &steal) != 8) return;
    struct ticks now = { user + nice + sys + idle + wait + irq + softirq + steal, idle + wait };
    uint64_t dt = now.total - previous.total, di = now.idle - previous.idle;
    if (previous.total && now.total > previous.total && di <= dt)
        snprintf(value, size, "%.0f%%", 100.0 * (dt - di) / dt);
    previous = now;
}

static void memory(void) {
    unsigned total = 0, available = UINT32_MAX;
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char text[128];
        while (fgets(text, sizeof text, f)) {
            if (sscanf(text, "MemTotal: %u", &total) == 1) continue;
            if (sscanf(text, "MemAvailable: %u", &available) == 1) break;
        }
        fclose(f);
    }
    char used[16] = "--", busy[16] = "--";
    if (total && available <= total) {
        snprintf(used, sizeof used, "%.1f%%", 100.0 * (total - available) / total);
        space_row(0, "Available", 1024.0 * available);
        space_row(1, "Total", 1024.0 * total);
    }
    headline(used, "RAM in use");
    cpu_usage(busy, sizeof busy);
    row(2, "CPU busy", busy);
}

static void system_info(void) {
    char buf[64], uptime[24] = "--", fw[24] = "--", recovery[24] = "--";
    unsigned seconds;
    if (line("/proc/uptime", buf, sizeof buf) && sscanf(buf, "%u", &seconds) == 1) {
        if (seconds >= 86400) snprintf(uptime, sizeof uptime, "%ud %uh", seconds/86400, seconds/3600%24);
        else snprintf(uptime, sizeof uptime, "%uh %02um", seconds/3600, seconds/60%60);
    }
    headline(uptime, "Since boot");
    FILE *f = fopen("/etc/product_version/version.in", "r");
    if (f) {
        unsigned version;
        while (fgets(buf, sizeof buf, f)) {
            if (sscanf(buf, "MAIN_OS_VER=%u", &version) == 1)
                snprintf(fw, sizeof fw, "%u.%02u", version/100, version%100);
            if (sscanf(buf, "RECOVERY_OS_VER=%u", &version) == 1)
                snprintf(recovery, sizeof recovery, "%u", version);
        }
        fclose(f);
    }
    row(0, "Firmware", fw);
    row(1, "Recovery", recovery);
    struct utsname u;
    if (!uname(&u)) u.release[12] = 0;
    else u.release[0] = 0;
    row(2, "Kernel", u.release);
}

static int render(enum page page, int preview) {
    screen_clear();
    for (int i = 0; i < PAGES; ++i)
        screen_text(130 + i*20, 25, 3, i == (int)page ? BLUE : DIM, "-");
    screen_text(180, 57, 3, BLUE, titles[page]);
    switch (page) {
        case POWER: battery(); break;
        case STORAGE: storage(CARD); break;
        case CARD_ID: card_id(); break;
        case INTERNAL: storage(USERDATA); break;
        case MEMORY: memory(); break;
        case SYSTEM: system_info(); break;
        case PAGES: return 1;
    }
    screen_text(180, 284, 2, MUTED, "Vol page  Play exit");
    return preview ? screen_preview() : screen_show(1);
}

static int64_t millis(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--preview") && argv[2][0] >= '1' &&
        argv[2][0] <= '0' + PAGES && !argv[2][1]) return render(argv[2][0] - '1', 1);
    if (argc != 1) return 1;
    struct pollfd input = { .fd = disc_hw_keys_open(), .events = POLLIN };
    if (input.fd < 0) {
        screen_clear();
        screen_text(180, 170, 2, WARN, "Buttons unavailable");
        screen_show(1);
        sleep(3);
        return 1;
    }
    int status = 0;
    enum page page = POWER;
    int64_t refresh = 0, quit = millis() + 120000;
    for (;;) {
        int64_t now = millis();
        if (now >= quit) break;
        if (now >= refresh) {
            if (render(page, 0)) { status = 1; break; }
            refresh = now + (page == MEMORY ? 1000 : 2000);
        }
        int rc = poll(&input, 1, (refresh < quit ? refresh : quit) - now);
        if (!rc || (rc < 0 && errno == EINTR)) continue;
        if (rc < 0 || !(input.revents & POLLIN)) { status = 1; break; }
        unsigned code;
        int value;
        int event = disc_hw_keys_read(input.fd, &code, &value);
        if (event == -EAGAIN) continue;
        if (event != 1) { status = 1; break; }
        /* The DISC also emits distinct long-press codes for the volume keys. */
        if (value != 1 || code == 262 || code == 263) continue;
        int key = disc_hw_key_from_code(code);
        if (key == DISC_KEY_PLAY) break;
        if (key != DISC_KEY_VOLUME_UP && key != DISC_KEY_VOLUME_DOWN) continue;
        page = (page + (key == DISC_KEY_VOLUME_UP ? 1 : PAGES - 1)) % PAGES;
        previous = (struct ticks){0};
        refresh = 0;
        quit = millis() + 120000;
    }
    close(input.fd);
    return status;
}
