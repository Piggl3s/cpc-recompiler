"""Generates src/roms.c (ROM images) and src/embedded.c (runtime sources the
builder writes out to compile a game)."""
import os
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
S = os.path.join(root, 'src')
def carray(name, data):
    out = ['const unsigned char %s[%d] = {' % (name, len(data))]
    for i in range(0, len(data), 32):
        out.append(','.join(str(b) for b in data[i:i + 32]) + ',')
    out.append('};')
    return '\n'.join(out)
roms = [('rom_os464', 'os464.rom'), ('rom_basic10', 'basic1-0.rom'), ('rom_amsdos_img', 'amsdos.rom')]
txt = ['/* Amstrad CPC 464 OS, BASIC 1.0 and AMSDOS ROMs. Amstrad have given permission',
       '   for these to be redistributed for emulation; they keep the copyright. */']
for n, f in roms:
    txt.append(carray(n, open(os.path.join(root, 'roms', f), 'rb').read()))
open(os.path.join(S, 'roms.c'), 'w').write('\n'.join(txt) + '\n')

files = ['cpc.c', 'cpc.h', 'fdc.c', 'tape.c', 'z80.h', 'z80_core.c', 'z80_interp.c', 'z80_tables.c', 'z80_tables.h',
         'blocks_rt.c', 'blocks_rt.h', 'win_runner.c', 'runner.h', 'win_main.c', 'win32api.h', 'minicrt.c', 'roms.c', 'game_media.c', 'osd_font.c', 'padmap.c', 'padmap.h', 'screen.c', 'screen.h']
files += ['inc/' + f for f in sorted(os.listdir(os.path.join(S, 'inc')))]
libs = ['kernel32.lib', 'user32.lib', 'gdi32.lib', 'winmm.lib', 'game.res']
out = ['/* Generated: runtime sources embedded in the builder. */', '#include "embedded.h"']
entries = []
for i, f in enumerate(files + libs):
    p = os.path.join(S, f) if f in files else os.path.join(root, 'lib', f)
    data = open(p, 'rb').read()
    out.append(carray('emb_%d' % i, data).replace('const unsigned char', 'static const unsigned char'))
    entries.append('{"%s", emb_%d, %d}' % (f, i, len(data)))
out.append('const EmbFile embedded_files[] = {' + ',\n'.join(entries) + ',\n{0,0,0}};')

# Switch / desktop SDL2 project: portable sources (into source/) + build files
sw_src = ['cpc.c', 'cpc.h', 'fdc.c', 'tape.c', 'z80.h', 'z80_core.c', 'z80_interp.c', 'z80_tables.c', 'z80_tables.h',
          'blocks_rt.c', 'blocks_rt.h', 'game_media.c', 'runner.h', 'osd_font.c', 'roms.c', 'sdl_main.c', 'sdl_game.h', 'padmap.c', 'padmap.h', 'screen.c', 'screen.h']
sw_entries = []
base = len(files) + len(libs)
for j, f in enumerate(sw_src):
    data = open(os.path.join(S, f), 'rb').read()
    out.append(carray('embs_%d' % j, data).replace('const unsigned char', 'static const unsigned char'))
    sw_entries.append('{"source/%s", embs_%d, %d}' % (f, j, len(data)))
for k, (f, dest) in enumerate([('Makefile.switch', 'Makefile'), ('switch_icon.jpg', 'icon.jpg'), ('build_desktop.sh', 'build_desktop.sh')]):
    data = open(os.path.join(root, 'lib', f), 'rb').read()
    out.append(carray('embx_%d' % k, data).replace('const unsigned char', 'static const unsigned char'))
    sw_entries.append('{"%s", embx_%d, %d}' % (dest, k, len(data)))
out.append('const EmbFile switch_files[] = {' + ',\n'.join(sw_entries) + ',\n{0,0,0}};')
open(os.path.join(S, 'embedded.c'), 'w').write('\n'.join(out) + '\n')
print('embedded', len(files) + len(libs), 'files')
