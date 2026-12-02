/* Game controller button mapping, shared by the Windows runner (Xbox / XInput
   pads) and the SDL runner (Switch, desktop). Each of 14 pad buttons can be
   mapped to a CPC key or a special action; the map is a text list such as
   "A=FIRE X=SPACE R=\". Switch and Xbox button names both work:
     A B X Y   L/LB  R/RB  ZL/LT  ZR/RT  PLUS/START  MINUS/BACK  UP DOWN LEFT RIGHT
   MINUS (BACK) is also a modifier: with R or L it changes the screen size, with
   PLUS (START) it quits; on its own it does its job when let go. */
#ifndef PADMAP_H
#define PADMAP_H

enum { PB_A, PB_B, PB_X, PB_Y, PB_L, PB_R, PB_ZL, PB_ZR, PB_PLUS, PB_MINUS, PB_UP, PB_DOWN, PB_LEFT, PB_RIGHT, PB_COUNT };
enum { ACT_NONE = -1, ACT_FIRE = 1000, ACT_DISK, ACT_TURBO, ACT_PAUSE, ACT_VIEW };

#define PAD_DEFAULT_MAP "A=FIRE B=FIRE2 X=SPACE Y=RETURN L=1 R=2 ZL=Y ZR=N PLUS=ESC MINUS=DISK UP=JUP DOWN=JDOWN LEFT=JLEFT RIGHT=JRIGHT"

typedef struct { const char *name; int code; const char *desc; } PadName;
extern const PadName pad_names[];                 /* every name a button can be mapped to */
extern const char *pad_switch_names[PB_COUNT];    /* "A" ... "MINUS" "UP" ... */
extern const char *pad_xbox_names[PB_COUNT];      /* "A" ... "BACK" "UP" ... */

int pad_key_by_name(const char *n);               /* ACT_NONE if unknown */
int pad_name_known(const char *n);
/* parse the default map, then spec on top; vals (optional) gets each button's text */
void pad_parse(const char *spec, int map[PB_COUNT], char vals[PB_COUNT][16]);

/* runtime: feed button changes, call pad_tick() once a frame */
void pad_set_map(const char *spec);
int pad_map_key(int b);
void pad_button(int b, int down);
void pad_tick(void);
void pad_release_all(void);

/* provided by the runner */
void pad_host_disk(void);
void pad_host_view(void);
void pad_host_pause(void);
void pad_host_quit(void);
void pad_host_turbo(int on);
#endif
