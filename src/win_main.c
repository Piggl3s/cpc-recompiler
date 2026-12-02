/* Entry point. A game .exe carries its disk/tape image appended at the end;
   the recompiler tool runs the builder when it has none. */
#include "win32api.h"
#include "cpc.h"
#include "runner.h"

void builder_main(void);

void entry(void) {
    static GameCfg g;
    cpc_init(rom_os464, rom_basic10, rom_amsdos_img);
    if (payload_read(&g)) runner_main(&g);
#ifndef GAME_ONLY
    builder_main();
#else
    MessageBoxA(0, "This game has no game data attached.", "CPC game", 0x10);
#endif
    ExitProcess(0);
}
