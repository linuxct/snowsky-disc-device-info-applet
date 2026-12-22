/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Use the installer's embedded Nunito faces and the SDCR row primitives
 * for live readings as well as the standard menu. */
#include "panel.c"
#include <fcntl.h>
#include <mntent.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include "disc_hw.h"

#define BATTERY "/sys/class/power_supply/cw221X-bat/"
#define USERDATA "/usr/data"

/* Recovery sets its own brightness. A MainOS applet must not change the
 * very reading it is displaying. Keep the fallback button GPIOs only. */
int __real_gpio_write(const char *, const char *);
int __wrap_gpio_write(const char *path, const char *value) {
    return strncmp(path, "/sys/class/gpio/", 16) ? -1 : __real_gpio_write(path, value);
}

enum section { POWER, STORAGE, CARD_ID, INTERNAL, MEMORY, SYSTEM, EXIT };
static const struct page home = {
    .title = "Device Info", .count = EXIT + 1, .icon_column = 1,
    .row = {"Battery", "SD card", "Card ID", "User data", "Memory", "System", "Exit"},
    .icon = {NO_ICON, SD_CARD_ICON, LOG_ICON, NO_ICON, NO_ICON, INFO_ICON, BACK_ICON}
};

/* Draw only the symbols SDCR doesn't have. Use the actual row geometry
 * and focus style so icons follow volume, touch and preview selection. */
static void diagnostic_icons(lv_event_t *event) {
    lv_obj_t *screen = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    lv_draw_line_dsc_t pen;
    lv_draw_line_dsc_init(&pen);
    pen.width = 2;
    pen.round_start = pen.round_end = 1;
    for (unsigned i = 0; i < lv_obj_get_child_cnt(screen); ++i) {
        lv_obj_t *item = lv_obj_get_child(screen, i);
        if (!lv_obj_check_type(item, &lv_obj_class) || !lv_obj_has_flag(item, LV_OBJ_FLAG_CLICKABLE)) continue;
        int section = (intptr_t)lv_obj_get_event_user_data(item, select_row);
        if (section == EXIT) break;
        if (section != POWER && section != INTERNAL && section != MEMORY) continue;
        lv_area_t b;
        lv_obj_get_coords(item, &b);
        int x = b.x1 + 23, y = (b.y1 + b.y2) / 2;
        pen.color = lv_color_hex(lv_obj_get_style_border_width(item, 0) ? AMBER : MUTED);
        lv_draw_rect_dsc_t outline;
        lv_draw_rect_dsc_init(&outline);
        outline.bg_opa = LV_OPA_TRANSP;
        outline.border_width = 2;
        outline.border_color = pen.color;
        outline.radius = 3;
#define LINE(a,b,c,d) lv_draw_line(ctx, &pen, &(lv_point_t){x+(a), y+(b)}, &(lv_point_t){x+(c), y+(d)})
        if (section == POWER) {
            lv_draw_rect(ctx, &outline, &(lv_area_t){x-10, y-6, x+7, y+5});
            LINE(9,-2,9,1);
            for (int j = -6; j <= 0; j += 3) LINE(j,-2,j,1);
        } else if (section == INTERNAL) {
            lv_draw_rect(ctx, &outline, &(lv_area_t){x-9, y-8, x+8, y+7});
            LINE(-8,0,7,0);
            LINE(3,3,4,3);
        } else {
            lv_draw_rect(ctx, &outline, &(lv_area_t){x-7, y-7, x+6, y+6});
            lv_draw_rect(ctx, &outline, &(lv_area_t){x-3, y-3, x+2, y+2});
            for (int j = -4; j <= 4; j += 4) {
                LINE(j,-9,j,-7); LINE(j,6,j,8);
                LINE(-9,j,-7,j); LINE(6,j,8,j);
            }
        }
#undef LINE
    }
}

static struct {
    char value[24], caption[40], reading[3][32];
    int percent;
} sample;

static void headline(const char *text, const char *caption) {
    snprintf(sample.value, sizeof sample.value, "%s", text);
    snprintf(sample.caption, sizeof sample.caption, "%s", caption);
}

static void row(int index, const char *value) {
    snprintf(sample.reading[index], sizeof sample.reading[index], "%s", value);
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
    if (line(BATTERY "capacity", buf, sizeof buf) && sscanf(buf, "%d", &n) == 1 && n >= 0 && n <= 100) {
        sample.percent = n;
        snprintf(percent, sizeof percent, "%d%%", n);
    }
    line(BATTERY "status", status, sizeof status);
    headline(percent, !status[0] || !strcmp(status, "Unknown") ? "Charge level" : status);
    buf[0] = 0;
    if (!disc_hw_battery_voltage_uv(&uv) && uv > 0 && uv < 10000000)
        snprintf(buf, sizeof buf, "%.3f V", uv / 1000000.0);
    row(0, buf);
    buf[0] = 0;
    if (!disc_hw_battery_temperature_decic(&temp) && temp >= -999 && temp <= 999)
        snprintf(buf, sizeof buf, "%.1f °C", temp / 10.0);
    row(1, buf);
    buf[0] = 0;
    if (!disc_hw_backlight_get(&light) && light <= 100) snprintf(buf, sizeof buf, "%u%%", light);
    row(2, buf);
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

static void space_row(int index, double bytes) {
    static const char *const units[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    int unit = 0;
    while (bytes >= 1024 && unit < 4) { ++unit; bytes /= 1024; }
    char text[24];
    snprintf(text, sizeof text, unit == 0 ? "%.0f %s" : "%.2f %s", bytes, units[unit]);
    row(index, text);
}

static void storage(const char *path) {
    struct volume v;
    if (!volume_at(path, &v)) { headline("--", "Mount unavailable"); return; }
    const struct statvfs *s = &v.fs;
    double block = s->f_frsize ? s->f_frsize : s->f_bsize;
    uint64_t used = s->f_blocks - s->f_bfree;
    char value[16], detail[32];
    double percent = 100.0 * used / s->f_blocks;
    sample.percent = percent + 0.5;
    snprintf(value, sizeof value, "%.1f%%", percent);
    snprintf(detail, sizeof detail, "Used · %.12s · %s", v.type, s->f_flag & ST_RDONLY ? "RO" : "RW");
    headline(value, detail);
    space_row(0, block * s->f_bavail);
    space_row(1, block * used);
    space_row(2, block * s->f_blocks);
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
    /* Card-supplied product bytes are not guaranteed to be UTF-8. */
    for (char *s = text[0]; *s; ++s) if (*s < ' ' || *s > '~') *s = '?';
    headline(text[0][0] ? text[0] : "--", "Product code");
    for (int i = 0; i < 3; ++i) row(i, text[i + 1]);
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
        double percent = 100.0 * (total - available) / total;
        sample.percent = percent + 0.5;
        snprintf(used, sizeof used, "%.1f%%", percent);
        space_row(0, 1024.0 * available);
        space_row(1, 1024.0 * total);
    }
    headline(used, "RAM in use");
    cpu_usage(busy, sizeof busy);
    row(2, busy);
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
    row(0, fw);
    row(1, recovery);
    struct utsname u;
    if (!uname(&u)) {
        u.release[20] = 0;
        row(2, u.release);
    }
}

static const char *const fields[][3] = {
    [POWER] = {"Voltage", "Temperature", "Brightness"},
    [STORAGE] = {"Available", "Used", "Total"},
    [CARD_ID] = {"Made", "Maker ID", "OEM ID"},
    [MEMORY] = {"Available", "Total", "CPU busy"},
    [SYSTEM] = {"Firmware", "Recovery", "Kernel"}
};

static lv_ft_info_t large;
static lv_obj_t *primary, *subtitle, *meter, *values[3];

static void detail(enum section section) {
    clear();
    label(45, 208, TITLE, GREEN, home.row[section]);
    primary = text_box(94, 263, TITLE, WHITE, "", 1, 0);
    subtitle = label(128, 284, BODY, MUTED, "");
    lv_obj_t *track = box(151, 240, section == SYSTEM || section == CARD_ID ? 1 : 5);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(track, lv_color_hex(0x283345), 0);
    lv_obj_set_style_radius(track, 3, 0);
    meter = box(151, 1, 5);
    lv_obj_set_style_bg_opa(meter, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(meter, lv_color_hex(GREEN), 0);
    lv_obj_set_style_radius(meter, 3, 0);
    for (int i = 0; i < 3; ++i) {
        int y = 178 + 29 * i;
        lv_obj_t *name = label(y, 118, BODY, MUTED, fields[section == INTERNAL ? STORAGE : section][i]);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_set_x(name, -74);
        values[i] = label(y, 146, EMPHASIS, WHITE, "");
        lv_obj_set_style_text_align(values[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_x(values[i], 60);
    }
    menu_row(0, 278, 216, 37, 1, 1);
    lv_obj_t *back = label(278, 79, SELECTED, AMBER, "Back");
    lv_obj_set_style_pad_left(back, 26, 0);
    lv_obj_clear_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(back, icon, LV_EVENT_DRAW_POST, (void *)(intptr_t)BACK_ICON);
    label(316, 180, SMALL, MUTED, "Vol + / −   Pages");
    previous = (struct ticks){0};
}

static void update(lv_obj_t *object, const char *value) {
    if (!*value) value = "--";
    if (strcmp(lv_label_get_text(object), value)) lv_label_set_text(object, value);
}

/* Refresh values in place. Rebuilding the page on every sample would
 * discard a touch in progress and repeatedly allocate the same labels. */
static void refresh(enum section section) {
    memset(&sample, 0, sizeof sample);
    sample.percent = -1;
    switch (section) {
        case POWER: battery(); break;
        case STORAGE: storage(CARD); break;
        case CARD_ID: card_id(); break;
        case INTERNAL: storage(USERDATA); break;
        case MEMORY: memory(); break;
        case SYSTEM: system_info(); break;
        case EXIT: return;
    }
    const lv_font_t *font = lv_txt_get_width(sample.value, strlen(sample.value), large.font, 0,
                                             LV_TEXT_FLAG_NONE) <= 263 ? large.font : fonts[TITLE].font;
    if (lv_obj_get_style_text_font(primary, 0) != font) {
        lv_obj_set_style_text_font(primary, font, 0);
        lv_obj_set_height(primary, font->line_height);
    }
    update(primary, sample.value);
    update(subtitle, sample.caption);
    if (sample.percent > 0) {
        int width = (240 * sample.percent + 50) / 100;
        lv_obj_set_width(meter, width);
        lv_obj_set_x(meter, (width - 240) / 2);
        lv_obj_clear_flag(meter, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(meter, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 3; ++i) update(values[i], sample.reading[i]);
    lv_refr_now(NULL);
}

static int navigate(void) {
    int focus = 0, reading = 0;
    uint32_t last = lv_tick_get(), sampled = last;
    view_show(&home, focus);
    platform_release();
    while (platform_ready()) {
        tick();
        if (lv_tick_elaps(last) >= 120000) return 0;
        enum key key = platform_poll();
        int tap = view_tapped();
        if (key == NAV_LOST) return 1;
        if (tap == SWIPE_NEXT) key = NAV_NEXT;
        if (tap == SWIPE_PREV) key = NAV_PREV;
        if (tap >= 0 && tap < (reading ? 1 : home.count)) {
            if (!reading) focus = tap;
            key = NAV_SELECT;
        }
        if (key == NAV_SELECT || key == NAV_BACK) {
            if (!reading && (key == NAV_BACK || focus == EXIT)) return 0;
            reading = !reading;
            if (reading) lv_obj_remove_event_cb(lv_scr_act(), diagnostic_icons);
            else lv_obj_add_event_cb(lv_scr_act(), diagnostic_icons, LV_EVENT_DRAW_POST, NULL);
            platform_release();
        } else if (key == NAV_NEXT || key == NAV_PREV) {
            int count = reading ? EXIT : home.count;
            focus = (focus + (key == NAV_NEXT ? 1 : count - 1)) % count;
        } else {
            if (reading && lv_tick_elaps(sampled) >= (focus == MEMORY ? 1000u : 2000u)) {
                refresh(focus);
                sampled = lv_tick_get();
            }
            continue;
        }
        last = lv_tick_get();
        if (reading) {
            detail(focus);
            refresh(focus);
            sampled = last;
        } else view_show(&home, focus);
    }
    return 1;
}

static int preview_section(int section) {
    detail(section);
    refresh(section);
    const lv_color_t *pixel = preview_driver.user_data;
    if (printf("P6\n360 360\n255\n") < 0) return 1;
    for (int y = 0; y < 360; ++y) {
        unsigned char row[360 * 3];
        for (int x = 0; x < 360; ++x, ++pixel) {
            row[3*x] = pixel->ch.red;
            row[3*x+1] = pixel->ch.green;
            row[3*x+2] = pixel->ch.blue;
        }
        if (fwrite(row, sizeof row, 1, stdout) != 1) return 1;
    }
    return fflush(stdout) != 0;
}

int main(int argc, char **argv) {
    int preview = argc >= 2 && !strcmp(argv[1], "--preview");
    if (argc != 1 && (!preview || argc > 3)) return 1;
    if (argc == 3 && (argv[2][0] < '1' || argv[2][0] >= '1' + EXIT || argv[2][1])) return 1;
    int status = 1;
    if (!panel_open(preview)) {
        large.name = FACE("750");
        large.mem = nunito750;
        large.mem_size = nunito750_end - nunito750;
        large.weight = 38;
        if (lv_ft_font_init(&large)) {
            if (argc != 3) lv_obj_add_event_cb(lv_scr_act(), diagnostic_icons, LV_EVENT_DRAW_POST, NULL);
            if (!preview) status = navigate();
            else status = argc == 2 ? panel_preview(&home) : preview_section(argv[2][0] - '1');
        }
    }
    panel_close();
    return status;
}
