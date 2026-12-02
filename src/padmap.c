/* Game controller button mapping (see padmap.h). */
#include "padmap.h"
#include "cpc.h"
#include <string.h>

const char *pad_switch_names[PB_COUNT] = {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "PLUS", "MINUS", "UP", "DOWN", "LEFT", "RIGHT"};
const char *pad_xbox_names[PB_COUNT] = {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "START", "BACK", "UP", "DOWN", "LEFT", "RIGHT"};

const PadName pad_names[] = {
    {"FIRE", ACT_FIRE, "joystick fire (both buttons)"}, {"FIRE1", 77, "joystick fire 1"}, {"FIRE2", 76, "joystick fire 2"},
    {"JUP", 72, "joystick up"}, {"JDOWN", 73, "joystick down"}, {"JLEFT", 74, "joystick left"}, {"JRIGHT", 75, "joystick right"},
    {"CUP", 0, "cursor up"}, {"CDOWN", 2, "cursor down"}, {"CLEFT", 8, "cursor left"}, {"CRIGHT", 1, "cursor right"},
    {"DISK", ACT_DISK, "next disk / tape (multi-disk games)"}, {"TURBO", ACT_TURBO, "fast forward while held"},
    {"PAUSE", ACT_PAUSE, "pause"}, {"SCREEN", ACT_VIEW, "change screen size"}, {"VIEW", ACT_VIEW, "change screen size"},
    {"NONE", ACT_NONE, "nothing"},
    {"SPACE", 47, "SPACE key"}, {"RETURN", 18, "RETURN key (big)"}, {"ENTER", 6, "ENTER key (small, on keypad)"}, {"KPENTER", 6, "ENTER key (small, on keypad)"},
    {"KP0", 15, "keypad 0 key"}, {"KP1", 13, "keypad 1 key"}, {"KP2", 14, "keypad 2 key"}, {"KP3", 5, "keypad 3 key"},
    {"KP4", 20, "keypad 4 key"}, {"KP5", 12, "keypad 5 key"}, {"KP6", 4, "keypad 6 key"}, {"KP7", 10, "keypad 7 key"},
    {"KP8", 11, "keypad 8 key"}, {"KP9", 3, "keypad 9 key"},
    {"F.", 7, "keypad . key"}, {"KP.", 7, "keypad . key"}, {"KPDOT", 7, "keypad . key"}, {"ESC", 66, "ESC key"},
    {"TAB", 68, "TAB key"}, {"DEL", 79, "DEL key"}, {"COPY", 9, "COPY key"}, {"CLR", 16, "CLR key"}, {"SHIFT", 21, "SHIFT key"},
    {"CONTROL", 23, "CONTROL key"}, {"CTRL", 23, "CONTROL key"}, {"CAPS", 70, "CAPS LOCK key"}, {"CAPSLOCK", 70, "CAPS LOCK key"},
    {"F0", 15, "keypad 0 key (f0)"}, {"F1", 13, "keypad 1 key (f1)"}, {"F2", 14, "keypad 2 key (f2)"}, {"F3", 5, "keypad 3 key (f3)"}, {"F4", 20, "keypad 4 key (f4)"},
    {"F5", 12, "keypad 5 key (f5)"}, {"F6", 4, "keypad 6 key (f6)"}, {"F7", 10, "keypad 7 key (f7)"}, {"F8", 11, "keypad 8 key (f8)"}, {"F9", 3, "keypad 9 key (f9)"},
    {"\\", 22, "\\ key"}, {"BACKSLASH", 22, "\\ key"}, {"[", 17, "[ key"}, {"]", 19, "] key"}, {"-", 25, "- key"},
    {"DASH", 25, "- key"}, {"^", 24, "^ key"}, {"@", 26, "@ key"}, {";", 28, "; key"}, {"SEMICOLON", 28, "; key"},
    {":", 29, ": key"}, {"COLON", 29, ": key"}, {"/", 30, "/ key"}, {"SLASH", 30, "/ key"}, {".", 31, ". key (main keyboard)"},
    {"DOT", 31, ". key (main keyboard)"}, {"PERIOD", 31, ". key (main keyboard)"}, {"COMMA", 39, ", key"},
    {0, 0, 0}};

static int single_key(const char *n) {   /* A-Z and the main-keyboard 0-9 */
    if (!n[0] || n[1]) return -2;
    char c = n[0];
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    static const unsigned char L[26] = {69, 54, 62, 61, 58, 53, 52, 44, 35, 45, 37, 36, 38, 46, 34, 27, 67, 50, 60, 51, 42, 55, 59, 63, 43, 71};
    static const unsigned char D[10] = {32, 64, 65, 57, 56, 49, 48, 41, 40, 33};
    if (c >= 'A' && c <= 'Z') return L[c - 'A'];
    if (c >= '0' && c <= '9') return D[c - '0'];
    return -2;
}
int pad_key_by_name(const char *n) {
    for (int i = 0; pad_names[i].name; i++) if (!strcmp(n, pad_names[i].name)) return pad_names[i].code;
    int k = single_key(n);
    return k >= 0 ? k : ACT_NONE;
}
int pad_name_known(const char *n) {
    for (int i = 0; pad_names[i].name; i++) if (!strcmp(n, pad_names[i].name)) return 1;
    return single_key(n) >= 0;
}
static int button_index(const char *name) {
    for (int b = 0; b < PB_COUNT; b++)
        if (!strcmp(name, pad_switch_names[b]) || !strcmp(name, pad_xbox_names[b])) return b;
    if (!strcmp(name, "SELECT")) return PB_MINUS;
    return -1;
}
void pad_parse(const char *spec, int map[PB_COUNT], char vals[PB_COUNT][16]) {
    for (int pass = 0; pass < 2; pass++) {
        const char *s = pass == 0 ? PAD_DEFAULT_MAP : spec;
        while (s && *s) {
            while (*s == ' ' || *s == ',') s++;
            if (!*s) break;
            char name[16], val[16]; int i = 0;
            while (*s && *s != '=' && *s != ' ' && *s != ',' && i < 15) { char c = *s++; name[i++] = (char)((c >= 'a' && c <= 'z') ? c - 32 : c); }
            name[i] = 0;
            if (*s != '=') { while (*s && *s != ' ' && *s != ',') s++; continue; }
            s++; i = 0;
            while (*s && *s != ' ' && *s != ',' && i < 15) { char c = *s++; val[i++] = (char)((c >= 'a' && c <= 'z') ? c - 32 : c); }
            val[i] = 0;
            int b = button_index(name);
            if (b < 0) continue;
            if (map) map[b] = pad_key_by_name(val);
            if (vals) strcpy(vals[b], val);
        }
    }
}

/* ---------------- runtime ---------------- */
static int pmap[PB_COUNT];
static unsigned char pdown[PB_COUNT];
static int minus_combo, tap_key = ACT_NONE, tap_timer;

void pad_set_map(const char *spec) { pad_parse(spec, pmap, 0); }
int pad_map_key(int b) { return (b >= 0 && b < PB_COUNT) ? pmap[b] : ACT_NONE; }

static void act(int k, int down) {
    if (k == ACT_NONE) return;
    if (k == ACT_FIRE) { cpc_key(76, down); cpc_key(77, down); return; }
    if (k == ACT_DISK) { if (down) pad_host_disk(); return; }
    if (k == ACT_TURBO) { pad_host_turbo(down); return; }
    if (k == ACT_PAUSE) { if (down) pad_host_pause(); return; }
    if (k == ACT_VIEW) { if (down) pad_host_view(); return; }
    cpc_key(k, down);
}
void pad_button(int b, int down) {
    if (b < 0 || b >= PB_COUNT || pdown[b] == down) return;
    pdown[b] = (unsigned char)down;
    if (b == PB_MINUS) {
        if (down) { minus_combo = 0; if (pdown[PB_PLUS]) { minus_combo = 1; pad_host_quit(); } return; }
        if (minus_combo) return;
        int k = pmap[PB_MINUS];
        if (k == ACT_NONE || k == ACT_TURBO) return;
        act(k, 1);
        if (k < ACT_FIRE || k == ACT_FIRE) { tap_key = k; tap_timer = 4; }   /* a key: hold it 4 frames */
        return;
    }
    if (pdown[PB_MINUS]) {
        if (down) {
            minus_combo = 1;
            if (b == PB_R || b == PB_L) pad_host_view();
            else if (b == PB_PLUS) pad_host_quit();
        } else act(pmap[b], 0);   /* let go of anything held from before */
        return;
    }
    act(pmap[b], down);
}
void pad_tick(void) {
    if (tap_timer && !--tap_timer) { act(tap_key, 0); tap_key = ACT_NONE; }
}
void pad_release_all(void) {
    for (int b = 0; b < PB_COUNT; b++) if (pdown[b] && b != PB_MINUS) act(pmap[b], 0);
    memset(pdown, 0, sizeof pdown);
    minus_combo = 0;
}
