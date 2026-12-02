/* SDL2 frontend for recompiled CPC games: Nintendo Switch (devkitPro +
   switch-sdl2) and desktop Linux/macOS. The game's disks/tapes, start
   command and button map are compiled in (game_data.c). */
#include <SDL.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "cpc.h"
#include "runner.h"
#include "blocks_rt.h"
#include "sdl_game.h"
#include "padmap.h"
#include "screen.h"

#define AUDIO_FRAME (AUDIO_RATE / 50)

static GameCfg game;
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static SDL_AudioDeviceID audio;
static int quit_flag, paused, turbo_hold, joy_mode;
static char osd_text[64];
static int osd_timer, last_swaps, cur_tape;

/* ---------------- button map, actions, screen size ---------------- */
/* The map comes from the builder as "A=FIRE B=SPACE ..." (see padmap.h). */
static char cfg_path[512];
void sdl_parse_buttons(const char *spec) { pad_set_map(spec); }
int sdl_button_key(int b) { return pad_map_key(b); }

static void osd(const char *t) { snprintf(osd_text, sizeof osd_text, "%s", t); osd_timer = 120; }
static void media_notice(void) {
    char t[64];
    if (game.media == MEDIA_DSK) snprintf(t, sizeof t, "DISK %d OF %d INSERTED", dsk_current() + 1, dsk_count());
    else snprintf(t, sizeof t, "TAPE %d OF %d INSERTED", cur_tape + 1, game.nimg);
    osd(t);
}
static void swap_media(void) {
    if (game.nimg < 2) { osd("ONLY ONE DISK"); return; }
    if (game.media == MEDIA_DSK) dsk_select((dsk_current() + 1) % dsk_count());
    else { cur_tape = (cur_tape + 1) % game.nimg; tape_insert(game.img[cur_tape], game.img_len[cur_tape]); }
    media_notice();
}
static void cycle_view(void) { screen_cycle(cfg_path); osd(view_names[view_mode]); }
void pad_host_disk(void) { swap_media(); }
void pad_host_view(void) { cycle_view(); }
void pad_host_pause(void) { paused ^= 1; }
void pad_host_quit(void) { quit_flag = 1; }
void pad_host_turbo(int on) { turbo_hold = on; }

/* ---------------- keyboard (desktop) ---------------- */
static int scancode_to_cpc(int sc) {
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return pad_key_by_name((char[]){(char)('A' + sc - SDL_SCANCODE_A), 0});
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return pad_key_by_name((char[]){(char)('1' + sc - SDL_SCANCODE_1), 0});
    switch (sc) {
    case SDL_SCANCODE_0: return 32;
    case SDL_SCANCODE_UP: return joy_mode ? 72 : 0;
    case SDL_SCANCODE_DOWN: return joy_mode ? 73 : 2;
    case SDL_SCANCODE_LEFT: return joy_mode ? 74 : 8;
    case SDL_SCANCODE_RIGHT: return joy_mode ? 75 : 1;
    case SDL_SCANCODE_RETURN: return 18;
    case SDL_SCANCODE_KP_ENTER: return 6;
    case SDL_SCANCODE_SPACE: return 47;
    case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return 21;
    case SDL_SCANCODE_LCTRL: return 23;
    case SDL_SCANCODE_RCTRL: return joy_mode ? 76 : 23;
    case SDL_SCANCODE_LALT: return 9;
    case SDL_SCANCODE_ESCAPE: return 66;
    case SDL_SCANCODE_TAB: return 68;
    case SDL_SCANCODE_CAPSLOCK: return 70;
    case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_DELETE: return 79;
    case SDL_SCANCODE_HOME: return 16;
    case SDL_SCANCODE_MINUS: return 25;
    case SDL_SCANCODE_EQUALS: return 24;
    case SDL_SCANCODE_LEFTBRACKET: return 17;
    case SDL_SCANCODE_RIGHTBRACKET: return 19;
    case SDL_SCANCODE_SEMICOLON: return 28;
    case SDL_SCANCODE_APOSTROPHE: return 26;
    case SDL_SCANCODE_BACKSLASH: case SDL_SCANCODE_NONUSBACKSLASH: return 22;
    case SDL_SCANCODE_COMMA: return 39;
    case SDL_SCANCODE_PERIOD: return 31;
    case SDL_SCANCODE_SLASH: return 30;
    case SDL_SCANCODE_F1: return 13;
    case SDL_SCANCODE_F2: return 14;
    case SDL_SCANCODE_F3: return 5;
    case SDL_SCANCODE_F4: return 20;
    }
    return -1;
}

/* ---------------- controllers ---------------- */
#ifdef __SWITCH__
/* switch-sdl2 exposes the Joy-Cons / Pro Controller as joysticks with
   fixed button numbers */
static SDL_Joystick *joys[4];
static const int sw_button_to_pb[16] = {PB_A, PB_B, PB_X, PB_Y, -1, -1, PB_L, PB_R, PB_ZL, PB_ZR, PB_PLUS, PB_MINUS,
                                        PB_LEFT, PB_UP, PB_RIGHT, PB_DOWN};
#else
static SDL_GameController *pads[4];
static int gc_button_to_pb(int b) {
    switch (b) {
    case SDL_CONTROLLER_BUTTON_A: return PB_A;
    case SDL_CONTROLLER_BUTTON_B: return PB_B;
    case SDL_CONTROLLER_BUTTON_X: return PB_X;
    case SDL_CONTROLLER_BUTTON_Y: return PB_Y;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return PB_L;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return PB_R;
    case SDL_CONTROLLER_BUTTON_START: return PB_PLUS;
    case SDL_CONTROLLER_BUTTON_BACK: return PB_MINUS;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return PB_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return PB_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return PB_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return PB_RIGHT;
    }
    return -1;
}
#endif
static int stick_x, stick_y;
static void stick_to_dpad(void) {
    /* the left stick acts as the d-pad, on top of the real d-pad buttons */
    static int sl, sr, su, sd;
    int l = stick_x < -16000, r = stick_x > 16000, u = stick_y < -16000, d = stick_y > 16000;
    if (l != sl) { sl = l; pad_button(PB_LEFT, l); }
    if (r != sr) { sr = r; pad_button(PB_RIGHT, r); }
    if (u != su) { su = u; pad_button(PB_UP, u); }
    if (d != sd) { sd = d; pad_button(PB_DOWN, d); }
}

static void handle_events(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: quit_flag = 1; break;
        case SDL_KEYDOWN: case SDL_KEYUP: {
            int down = e.type == SDL_KEYDOWN, sc = e.key.keysym.scancode;
            if (down && !e.key.repeat) {
                if (sc == SDL_SCANCODE_F5) { joy_mode ^= 1; cpc_keys_clear(); osd(joy_mode ? "ARROWS = JOYSTICK" : "ARROWS = CURSOR KEYS"); break; }
                if (sc == SDL_SCANCODE_F6) { swap_media(); break; }
                if (sc == SDL_SCANCODE_F8) { paused ^= 1; break; }
                if (sc == SDL_SCANCODE_F11) { static int fs; fs ^= 1; SDL_SetWindowFullscreen(win, fs ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0); break; }
                if (sc == SDL_SCANCODE_F12) { sdl_start_machine(); break; }
            }
            if (sc == SDL_SCANCODE_F9) { turbo_hold = down; break; }
            if (sc == SDL_SCANCODE_F7) { if (down) cycle_view(); break; }
            int k = scancode_to_cpc(sc);
            if (k >= 0) cpc_key(k, down);
            break; }
#ifdef __SWITCH__
        case SDL_JOYBUTTONDOWN: case SDL_JOYBUTTONUP:
            if (e.jbutton.button < 16) pad_button(sw_button_to_pb[e.jbutton.button], e.type == SDL_JOYBUTTONDOWN);
            break;
        case SDL_JOYAXISMOTION:
            if (e.jaxis.axis == 0) stick_x = e.jaxis.value;
            else if (e.jaxis.axis == 1) stick_y = e.jaxis.value;
            stick_to_dpad();
            break;
#else
        case SDL_CONTROLLERDEVICEADDED:
            for (int i = 0; i < 4; i++) if (!pads[i]) { pads[i] = SDL_GameControllerOpen(e.cdevice.which); break; }
            break;
        case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
            pad_button(gc_button_to_pb(e.cbutton.button), e.type == SDL_CONTROLLERBUTTONDOWN);
            break;
        case SDL_CONTROLLERAXISMOTION:
            if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) stick_x = e.caxis.value;
            else if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) stick_y = e.caxis.value;
            else if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) pad_button(PB_ZL, e.caxis.value > 16000);
            else if (e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) pad_button(PB_ZR, e.caxis.value > 16000);
            stick_to_dpad();
            break;
#endif
        }
    }
}

/* ---------------- on-screen messages ---------------- */
static void draw_osd(int ox, int oy) {
    if (osd_timer <= 0) return;
    osd_timer--;
    int n = (int)strlen(osd_text), x0 = ox + 16, y0 = oy + 16, sc = 2;
    for (int y = y0 - 8; y < y0 + 8 * sc + 8 && y < FB_H; y++)
        for (int x = x0 - 8; x < x0 + n * 8 * sc + 8 && x < FB_W; x++) fb[y * FB_W + x] = 0x101010;
    for (int i = 0; i < n; i++) {
        const unsigned char *gl = osd_font[(unsigned char)osd_text[i]];
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < 8; c++)
                if (gl[r] & (0x80 >> c))
                    for (int dy = 0; dy < sc; dy++)
                        for (int dx = 0; dx < sc; dx++) {
                            int x = x0 + (i * 8 + c) * sc + dx, y = y0 + r * sc + dy;
                            if (x < FB_W && y < FB_H) fb[y * FB_W + x] = 0xFFFF40;
                        }
    }
}

void sdl_start_machine(void) {
    cpc_use_amsdos(game.media != MEDIA_TAPE);
    cpc_reset();
    game_insert_media(&game);
    cur_tape = 0; last_swaps = 0;
    screen_reset();
    cpc_autotype(game.cmd);
}

/* one host frame; returns 0 when the game should exit */
static int16_t au[2048 * 2];
static int load_frames;
int sdl_frame(void) {
    handle_events();
    if (quit_flag) return 0;
    pad_tick();
    int busy = (game.media == MEDIA_TAPE && tape_motor_on()) || fdc_active_recently() || cpc_autotype_busy();
    load_frames = busy ? load_frames + 1 : 0;
    int loading = load_frames >= 25;
    if (!paused) {
        int extra = (loading ? 12 : 0) + (turbo_hold ? 6 : 0);
        for (int i = 0; i < extra; i++) cpc_run_frame(0, 0);
        int n = cpc_run_frame(au, 2048);
        /* Keep 2-6 frames of sound queued: enough lead that the device never
           runs dry, little enough to stay in sync with the picture. */
        if (audio) {
            static int16_t silence[AUDIO_FRAME * 2];
            Uint32 q = SDL_GetQueuedAudioSize(audio), fbytes = AUDIO_FRAME * 4;
            if (q < fbytes * 2) SDL_QueueAudio(audio, silence, fbytes);
            if (!extra && q < fbytes * 6) SDL_QueueAudio(audio, au, (Uint32)(n * 4));
        }
        if (fdc_swap_count != last_swaps) { last_swaps = fdc_swap_count; media_notice(); }
    }
    if (!paused) screen_update_crop();
    ScrRect sr = screen_source();
    draw_osd(sr.x, sr.y);
    /* present: full picture or zoom keep the CPC's shape; stretch fills the screen */
    SDL_UpdateTexture(tex, NULL, fb, FB_W * 4);
    int ow, oh;
    SDL_GetRendererOutputSize(ren, &ow, &oh);
    ScrRect dr = screen_dest(ow, oh);
    SDL_Rect src = {sr.x, sr.y, sr.w, sr.h}, dst = {dr.x, dr.y, dr.w, dr.h};
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, &src, &dst);
    SDL_RenderPresent(ren);
    return 1;
}

int main(int argc, char **argv) {
    game_builtin(&game);
    /* remember the screen size next to the program (sdmc:/switch/<game>.nro.cfg) */
    if (argc > 0 && argv[0] && argv[0][0] && strlen(argv[0]) < sizeof cfg_path - 5)
        snprintf(cfg_path, sizeof cfg_path, "%s.cfg", argv[0]);
    screen_load(cfg_path);
    sdl_parse_buttons(game_buttons());
    cpc_init(rom_os464, rom_basic10, rom_amsdos_img);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) < 0) return 1;
#ifdef __SWITCH__
    win = SDL_CreateWindow(game.title, 0, 0, 1280, 720, SDL_WINDOW_FULLSCREEN);
    for (int i = 0; i < 4 && i < SDL_NumJoysticks(); i++) joys[i] = SDL_JoystickOpen(i);
#else
    win = SDL_CreateWindow(game.title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, FB_W * 5 / 4, FB_H * 5 / 4, SDL_WINDOW_RESIZABLE);
#endif
    if (!win) return 1;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, FB_W, FB_H);
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof want);
    want.freq = AUDIO_RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (audio) {
        static int16_t lead[AUDIO_FRAME * 2 * 3];
        SDL_QueueAudio(audio, lead, sizeof lead);   /* 3 frames of lead */
        SDL_PauseAudioDevice(audio, 0);
    }
    blocks_init();
    sdl_start_machine();
#ifdef __SWITCH__
    osd("MINUS + R: SCREEN SIZE");
#else
    osd("F7: SCREEN SIZE");
#endif
    Uint64 freq = SDL_GetPerformanceFrequency(), next = SDL_GetPerformanceCounter();
    while (sdl_frame()) {
        /* 50 Hz, the CPC's frame rate */
        next += freq / 50;
        Uint64 now = SDL_GetPerformanceCounter();
        if (now > next + freq / 10 || next > now + freq / 10) next = now;
        while ((now = SDL_GetPerformanceCounter()) < next) {
            Uint64 ms = (next - now) * 1000 / freq;
            SDL_Delay(ms > 1 ? (Uint32)(ms - 1) : 0);
            if (ms <= 1) break;
        }
    }
    if (audio) SDL_CloseAudioDevice(audio);
    SDL_Quit();
    return 0;
}
