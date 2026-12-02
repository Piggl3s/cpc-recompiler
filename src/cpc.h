/* Amstrad CPC 464 machine model. */
#ifndef CPC_H
#define CPC_H
#include <stdint.h>
#include <stddef.h>

#define FB_W 768
#define FB_H 544          /* 272 monitor lines, each drawn twice */
#define AUDIO_RATE 44100

extern uint32_t fb[FB_W * FB_H];
extern int frame_ready;

/* ROM ids for code sources */
enum { SRC_RAM = 0, SRC_OS = 1, SRC_BASIC = 2, SRC_AMSDOS = 3 };
extern const uint8_t *rom_os, *rom_basic, *rom_amsdos;
int code_source(uint16_t addr);   /* which memory the CPU fetches addr from now */

void cpc_init(const uint8_t *os, const uint8_t *basic, const uint8_t *amsdos);
void cpc_reset(void);
void cpc_use_amsdos(int on);   /* tape games run on a plain 464 */
/* run one video frame; returns number of stereo samples written to audio */
int cpc_run_frame(int16_t *audio, int max_samples);

/* keyboard: CPC key numbers 0..79 */
void cpc_key(int key, int down);
void cpc_keys_clear(void);
void cpc_autotype(const char *text);     /* queue typed input ('\n' = RETURN) */
int cpc_autotype_busy(void);

/* media */
int dsk_insert(const uint8_t *data, size_t len);   /* replaces all disks */
int dsk_add(const uint8_t *data, size_t len);      /* another disk of the same game */
void dsk_select(int i);
int dsk_count(void);
int dsk_current(void);
void dsk_eject_all(void);
extern int fdc_auto_swap, fdc_swap_count;
int tape_insert(const uint8_t *data, size_t len);
int tape_motor_on(void);
int fdc_active_recently(void);

/* CPU execution hook used by the recompiled-block runtime */
typedef int (*block_exec_fn)(void);   /* runs a block at pc; returns 0 if none */
extern block_exec_fn block_exec;
/* optional tracer hook called before each interpreted/compiled block start */
typedef void (*trace_fn)(uint16_t pc);
extern trace_fn trace_hook;

/* disk/tape internals */
void fdc_reset(void);
uint8_t fdc_read_status(void);
uint8_t fdc_read_data(void);
void fdc_write_data(uint8_t v);
void fdc_motor(int on);
void tape_reset(void);
int tape_level(uint64_t now_us, int motor);
#endif
