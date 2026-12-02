"""Single source of truth for Z80 semantics.

Generates:
  src/z80_interp.c  - the interpreter (interp_one)
  src/z80_tables.c  - per-opcode tables for the recompiler: length, operand
                      layout, CPC timing, control-flow class and a C template
Templates use placeholders filled by the interpreter (runtime operands) or by
the block emitter (constants):
  @N  imm8   @NN imm16   @D signed displacement   @PC address of next instr
  @ADDR address of this instr   @JR relative target
"""
import math, os, sys

R8 = ['rB', 'rC', 'rD', 'rE', 'rH', 'rL', None, 'rA']
CCX = ['!(rF&FZ)', '(rF&FZ)', '!(rF&FC)', '(rF&FC)', '!(rF&FP)', '(rF&FP)', '!(rF&FS)', '(rF&FS)']
ALU = ['add8(%s,0);', 'add8(%s,rF&FC);', 'sub8(%s,0);', 'sub8(%s,rF&FC);', 'and8(%s);', 'xor8(%s);', 'or8(%s);', 'cp8(%s);']
ALUN = ['ADD A,', 'ADC A,', 'SUB ', 'SBC A,', 'AND ', 'XOR ', 'OR ', 'CP ']
CCN = ['NZ', 'Z', 'NC', 'C', 'PO', 'PE', 'P', 'M']
ROTN = ['RLC', 'RRC', 'RL', 'RR', 'SLA', 'SRA', 'SLL', 'SRL']
RN = ['B', 'C', 'D', 'E', 'H', 'L', '(HL)', 'A']
RPN = ['BC', 'DE', 'HL', 'SP']
RP2N = ['BC', 'DE', 'HL', 'AF']

# flow classes (must match z80_tables.h)
F_NONE, F_JP, F_JR, F_CALL, F_RST, F_RET, F_JPIND, F_END = range(8)


class E:
    def __init__(s, name, layout, T, tmpl, flow=F_NONE, cond=False, Tx=0, m1=1, override=None, override_x=None):
        s.name = name; s.layout = layout; s.T = T; s.tmpl = tmpl; s.flow = flow; s.cond = cond
        s.Tx = Tx; s.m1 = m1; s.override = override; s.override_x = override_x
    def nops(s):
        return s.override if s.override is not None else math.ceil(s.T / 4)
    def nops_x(s):
        if s.override_x is not None: return s.override_x
        if not s.Tx: return 0
        return math.ceil((s.T + s.Tx) / 4) - math.ceil(s.T / 4)


def pair_get(n, ix=None):
    if n == 'HL' and ix: return 'r' + ix
    return {'BC': 'BC', 'DE': 'DE', 'HL': 'HL', 'SP': 'rSP', 'AF': 'AF', 'IX': 'rIX', 'IY': 'rIY'}[n]


def pair_set(n, v, ix=None):
    if n == 'HL' and ix: return 'r%s=(uint16_t)(%s);' % (ix, v)
    if n == 'SP': return 'rSP=(uint16_t)(%s);' % v
    return 'SET%s(%s);' % (n, v)


def r8get(r, ix=None):
    if ix and r in (4, 5):
        return '((uint8_t)(r%s>>8))' % ix if r == 4 else '((uint8_t)r%s)' % ix
    return R8[r]


def r8set(r, v, ix=None):
    if ix and r in (4, 5):
        x = 'r' + ix
        if r == 4: return '%s=(uint16_t)((%s&0x00FF)|((uint16_t)(uint8_t)(%s)<<8));' % (x, x, v)
        return '%s=(uint16_t)((%s&0xFF00)|(uint8_t)(%s));' % (x, x, v)
    return '%s=(uint8_t)(%s);' % (R8[r], v)


def rname(r, ix=None):
    if ix and r in (4, 5): return ix + ('H' if r == 4 else 'L')
    return RN[r]


EA = 'uint16_t ea=(uint16_t)(r%s+@D);'


def base_table(ix=None):
    """Entries for unprefixed opcodes, or DD/FD-prefixed (ix='IX'/'IY').
    Returns dict op->E; for ix, only opcodes affected by the prefix."""
    t = {}
    pre = 4 if ix else 0
    m1 = 2 if ix else 1
    for op in range(256):
        x, y, z = op >> 6, (op >> 3) & 7, op & 7
        p, q = y >> 1, y & 1
        uses_hl = False
        e = None
        if x == 0:
            if z == 0:
                if y == 0: e = E('NOP', [], 4, '')
                elif y == 1: e = E("EX AF,AF'", [], 4, '{uint8_t t=rA;rA=xA;xA=t;t=rF;rF=xF;xF=t;}', override=1)
                elif y == 2: e = E('DJNZ @JR', ['d'], 8, 'rB=(uint8_t)(rB-1); if(rB){cyc+=@X; Z_JUMP(@JR);}', F_JR, True, Tx=5, override=3, override_x=1)
                elif y == 3: e = E('JR @JR', ['d'], 12, 'Z_JUMP(@JR);', F_JR, override=3)
                else: e = E('JR %s,@JR' % CCN[y - 4], ['d'], 7, 'if(%s){cyc+=@X; Z_JUMP(@JR);}' % CCX[y - 4], F_JR, True, Tx=5, override=2, override_x=1)
            elif z == 1:
                if q == 0:
                    if p == 2: uses_hl = True
                    nm = (ix if (ix and p == 2) else RPN[p])
                    e = E('LD %s,@NN' % nm, ['nn'], 10 + pre, pair_set(RPN[p], '@NN', ix))
                else:
                    uses_hl = True
                    a = pair_get('HL', ix); b = pair_get(RPN[p], ix)
                    e = E('ADD %s,%s' % (ix or 'HL', (ix if (ix and p == 2) else RPN[p])), [], 11 + pre, pair_set('HL', 'add16(%s,%s)' % (a, b), ix), override=3 + (1 if ix else 0))
            elif z == 2:
                if q == 0:
                    if p == 0: e = E('LD (BC),A', [], 7, 'WR(BC,rA);')
                    elif p == 1: e = E('LD (DE),A', [], 7, 'WR(DE,rA);')
                    elif p == 2: uses_hl = True; e = E('LD (@NN),%s' % (ix or 'HL'), ['nn'], 16 + pre, 'WR16(@NN,%s);' % pair_get('HL', ix))
                    else: e = E('LD (@NN),A', ['nn'], 13, 'WR(@NN,rA);')
                else:
                    if p == 0: e = E('LD A,(BC)', [], 7, 'rA=RD(BC);')
                    elif p == 1: e = E('LD A,(DE)', [], 7, 'rA=RD(DE);')
                    elif p == 2: uses_hl = True; e = E('LD %s,(@NN)' % (ix or 'HL'), ['nn'], 16 + pre, pair_set('HL', 'RD16(@NN)', ix))
                    else: e = E('LD A,(@NN)', ['nn'], 13, 'rA=RD(@NN);')
            elif z == 3:
                if p == 2: uses_hl = True
                nm = ix if (ix and p == 2) else RPN[p]
                v = pair_get(RPN[p], ix)
                e = E(('INC ' if q == 0 else 'DEC ') + nm, [], 6 + pre, pair_set(RPN[p], '%s%s1' % (v, '+' if q == 0 else '-'), ix), override=2 + (1 if ix else 0))
            elif z in (4, 5):
                fn = 'inc8' if z == 4 else 'dec8'
                nmo = 'INC ' if z == 4 else 'DEC '
                if y == 6:
                    uses_hl = True
                    if ix: e = E(nmo + '(%s+@D)' % ix, ['d'], 23, (EA % ix) + ' WR(ea,%s(RD(ea)));' % fn, override=6)
                    else: e = E(nmo + '(HL)', [], 11, '{uint16_t a=HL; WR(a,%s(RD(a)));}' % fn)
                else:
                    if y in (4, 5): uses_hl = True
                    e = E(nmo + rname(y, ix), [], 4 + pre, r8set(y, '%s(%s)' % (fn, r8get(y, ix)), ix))
            elif z == 6:
                if y == 6:
                    uses_hl = True
                    if ix: e = E('LD (%s+@D),@N' % ix, ['d', 'n'], 19, (EA % ix) + ' WR(ea,@N);', override=6)
                    else: e = E('LD (HL),@N', ['n'], 10, 'WR(HL,@N);')
                else:
                    if y in (4, 5): uses_hl = True
                    e = E('LD %s,@N' % rname(y, ix), ['n'], 7 + pre, r8set(y, '@N', ix))
            else:
                t_ = ['rlca();', 'rrca();', 'rla();', 'rra();', 'daa();', 'cpl();', 'scf();', 'ccf();'][y]
                e = E(['RLCA', 'RRCA', 'RLA', 'RRA', 'DAA', 'CPL', 'SCF', 'CCF'][y], [], 4, t_)
        elif x == 1:
            if y == 6 and z == 6:
                e = E('HALT', [], 4, 'halted=1; Z_JUMP(@PC);', F_END)
            elif y == 6 or z == 6:
                uses_hl = True
                if y == 6:
                    if ix: e = E('LD (%s+@D),%s' % (ix, RN[z]), ['d'], 19, (EA % ix) + ' WR(ea,%s);' % R8[z])
                    else: e = E('LD (HL),%s' % RN[z], [], 7, 'WR(HL,%s);' % R8[z])
                else:
                    if ix: e = E('LD %s,(%s+@D)' % (RN[y], ix), ['d'], 19, (EA % ix) + ' %s=RD(ea);' % R8[y])
                    else: e = E('LD %s,(HL)' % RN[y], [], 7, '%s=RD(HL);' % R8[y])
            else:
                if y in (4, 5) or z in (4, 5): uses_hl = True
                e = E('LD %s,%s' % (rname(y, ix), rname(z, ix)), [], 4 + pre, r8set(y, r8get(z, ix), ix))
        elif x == 2:
            if z == 6:
                uses_hl = True
                if ix: e = E(ALUN[y] + '(%s+@D)' % ix, ['d'], 19, (EA % ix) + ' ' + ALU[y] % 'RD(ea)')
                else: e = E(ALUN[y] + '(HL)', [], 7, ALU[y] % 'RD(HL)')
            else:
                if z in (4, 5): uses_hl = True
                e = E(ALUN[y] + rname(z, ix), [], 4 + pre, ALU[y] % r8get(z, ix))
        else:
            if z == 0:
                e = E('RET ' + CCN[y], [], 5, 'if(%s){cyc+=@X; Z_JUMP(POP16());}' % CCX[y], F_RET, True, Tx=6, override=2, override_x=2)
            elif z == 1:
                if q == 0:
                    if p == 2: uses_hl = True
                    nm = ix if (ix and p == 2) else RP2N[p]
                    e = E('POP ' + nm, [], 10 + pre, pair_set(RP2N[p], 'POP16()', ix))
                else:
                    if p == 0: e = E('RET', [], 10, 'Z_JUMP(POP16());', F_RET)
                    elif p == 1: e = E('EXX', [], 4, '{uint8_t t;t=rB;rB=xB;xB=t;t=rC;rC=xC;xC=t;t=rD;rD=xD;xD=t;t=rE;rE=xE;xE=t;t=rH;rH=xH;xH=t;t=rL;rL=xL;xL=t;}', override=1)
                    elif p == 2: uses_hl = True; e = E('JP (%s)' % (ix or 'HL'), [], 4 + pre, 'Z_JUMP(%s);' % pair_get('HL', ix), F_JPIND, override=1 + (1 if ix else 0))
                    else: uses_hl = True; e = E('LD SP,%s' % (ix or 'HL'), [], 6 + pre, 'rSP=%s;' % pair_get('HL', ix), override=2 + (1 if ix else 0))
            elif z == 2:
                e = E('JP %s,@NN' % CCN[y], ['nn'], 10, 'if(%s) Z_JUMP(@NN);' % CCX[y], F_JP, True, override=3)
            elif z == 3:
                if y == 0: e = E('JP @NN', ['nn'], 10, 'Z_JUMP(@NN);', F_JP, override=3)
                elif y == 1: e = None  # CB prefix
                elif y == 2: e = E('OUT (@N),A', ['n'], 11, 'io_out((uint16_t)((rA<<8)|@N),rA);', override=3)
                elif y == 3: e = E('IN A,(@N)', ['n'], 11, 'rA=io_in((uint16_t)((rA<<8)|@N));', override=3)
                elif y == 4:
                    uses_hl = True
                    g = pair_get('HL', ix)
                    e = E('EX (SP),%s' % (ix or 'HL'), [], 19 + pre, '{uint16_t t=RD16(rSP); WR16(rSP,%s); %s}' % (g, pair_set('HL', 't', ix)), override=6 + (1 if ix else 0))
                elif y == 5: e = E('EX DE,HL', [], 4, '{uint8_t t=rD;rD=rH;rH=t;t=rE;rE=rL;rL=t;}', override=1)
                elif y == 6: e = E('DI', [], 4, 'iff1=iff2=0;')
                else: e = E('EI', [], 4, 'iff1=iff2=1; ei_delay=1; Z_JUMP(@PC);', F_END)
            elif z == 4:
                e = E('CALL %s,@NN' % CCN[y], ['nn'], 10, 'if(%s){cyc+=@X; PUSH16(@PC); Z_JUMP(@NN);}' % CCX[y], F_CALL, True, Tx=7, override=3, override_x=2)
            elif z == 5:
                if q == 0:
                    if p == 2: uses_hl = True
                    nm = ix if (ix and p == 2) else RP2N[p]
                    e = E('PUSH ' + nm, [], 11 + pre, 'PUSH16(%s);' % pair_get(RP2N[p], ix), override=4 + (1 if ix else 0))
                elif p == 0: e = E('CALL @NN', ['nn'], 17, 'PUSH16(@PC); Z_JUMP(@NN);', F_CALL, override=5)
                else: e = None  # prefixes
            elif z == 6:
                e = E(ALUN[y] + '@N', ['n'], 7, ALU[y] % '@N')
            else:
                e = E('RST %02XH' % (y * 8), [], 11, 'PUSH16(@PC); Z_JUMP(0x%04X);' % (y * 8), F_RST, override=4)
        if e is None: continue
        e.m1 = m1
        if ix:
            if not uses_hl: continue
        t[op] = e
    return t


def cb_table(ix=None):
    t = {}
    for op in range(256):
        x, y, z = op >> 6, (op >> 3) & 7, op & 7
        if ix:
            pre = (EA % ix) + ' '
            mem = 'RD(ea)'
            cp = (' ' + R8[z] + '=v;') if z != 6 else ''
            dst = ('' if z == 6 else ',' + RN[z])
            if x == 0:
                e = E('%s (%s+@D)%s' % (ROTN[y], ix, dst), ['d'], 23, pre + '{uint8_t v=rot%d(%s); WR(ea,v);%s}' % (y, mem, cp), override=7)
            elif x == 1:
                e = E('BIT %d,(%s+@D)' % (y, ix), ['d'], 20, pre + 'bit_(%d,%s,(uint8_t)(ea>>8));' % (y, mem), override=6)
            elif x == 2:
                e = E('RES %d,(%s+@D)%s' % (y, ix, dst), ['d'], 23, pre + '{uint8_t v=(uint8_t)(%s&~%d); WR(ea,v);%s}' % (mem, 1 << y, cp), override=7)
            else:
                e = E('SET %d,(%s+@D)%s' % (y, ix, dst), ['d'], 23, pre + '{uint8_t v=(uint8_t)(%s|%d); WR(ea,v);%s}' % (mem, 1 << y, cp), override=7)
            e.m1 = 2
        else:
            if z == 6:
                if x == 0: e = E('%s (HL)' % ROTN[y], [], 15, '{uint16_t a=HL; WR(a,rot%d(RD(a)));}' % y, override=4)
                elif x == 1: e = E('BIT %d,(HL)' % y, [], 12, 'bit_(%d,RD(HL),rH);' % y, override=3)
                elif x == 2: e = E('RES %d,(HL)' % y, [], 15, '{uint16_t a=HL; WR(a,(uint8_t)(RD(a)&~%d));}' % (1 << y), override=4)
                else: e = E('SET %d,(HL)' % y, [], 15, '{uint16_t a=HL; WR(a,(uint8_t)(RD(a)|%d));}' % (1 << y), override=4)
            else:
                r = R8[z]
                if x == 0: e = E('%s %s' % (ROTN[y], RN[z]), [], 8, '%s=rot%d(%s);' % (r, y, r))
                elif x == 1: e = E('BIT %d,%s' % (y, RN[z]), [], 8, 'bit_(%d,%s,%s);' % (y, r, r))
                elif x == 2: e = E('RES %d,%s' % (y, RN[z]), [], 8, '%s=(uint8_t)(%s&~%d);' % (r, r, 1 << y))
                else: e = E('SET %d,%s' % (y, RN[z]), [], 8, '%s=(uint8_t)(%s|%d);' % (r, r, 1 << y))
            e.m1 = 2
        t[op] = e
    return t


def ed_table():
    t = {}
    for op in range(256):
        x, y, z = op >> 6, (op >> 3) & 7, op & 7
        p, q = y >> 1, y & 1
        e = None
        if x == 1:
            if z == 0:
                if y == 6: e = E('IN F,(C)', [], 12, '{uint8_t v=io_in(BC); rF=(uint8_t)((rF&FC)|szp[v]);}', override=4)
                else: e = E('IN %s,(C)' % RN[y], [], 12, '%s=io_in(BC); rF=(uint8_t)((rF&FC)|szp[%s]);' % (R8[y], R8[y]), override=4)
            elif z == 1:
                e = E('OUT (C),%s' % (RN[y] if y != 6 else '0'), [], 12, 'io_out(BC,%s);' % (R8[y] if y != 6 else '0'), override=4)
            elif z == 2:
                f = 'sbc16' if q == 0 else 'adc16'
                e = E(('SBC' if q == 0 else 'ADC') + ' HL,' + RPN[p], [], 15, 'SETHL(%s(HL,%s));' % (f, pair_get(RPN[p])), override=4)
            elif z == 3:
                if q == 0: e = E('LD (@NN),%s' % RPN[p], ['nn'], 20, 'WR16(@NN,%s);' % pair_get(RPN[p]), override=6)
                else: e = E('LD %s,(@NN)' % RPN[p], ['nn'], 20, pair_set(RPN[p], 'RD16(@NN)'), override=6)
            elif z == 4: e = E('NEG', [], 8, 'neg();')
            elif z == 5:
                e = E('RETI' if y == 1 else 'RETN', [], 14, 'iff1=iff2; Z_JUMP(POP16());', F_RET, override=4)
            elif z == 6:
                m = [0, 0, 1, 2, 0, 0, 1, 2][y]
                e = E('IM %d' % m, [], 8, 'im_mode=%d;' % m)
            else:
                if y == 0: e = E('LD I,A', [], 9, 'rI=rA;', override=3)
                elif y == 1: e = E('LD R,A', [], 9, 'rR=rA; m1cnt=0;', override=3)
                elif y == 2: e = E('LD A,I', [], 9, 'rA=rI; rF=(uint8_t)((rF&FC)|sz[rA]|(iff2?FP:0));', override=3)
                elif y == 3: e = E('LD A,R', [], 9, 'rA=R_VALUE(); rF=(uint8_t)((rF&FC)|sz[rA]|(iff2?FP:0));', override=3)
                elif y == 4: e = E('RRD', [], 18, 'rrd_();', override=5)
                elif y == 5: e = E('RLD', [], 18, 'rld_();', override=5)
        elif x == 2 and z <= 3 and y >= 4:
            dirn = 1 if y in (4, 6) else -1
            rep = y >= 6
            nm = [['LDI', 'CPI', 'INI', 'OUTI'], ['LDD', 'CPD', 'IND', 'OUTD'], ['LDIR', 'CPIR', 'INIR', 'OTIR'], ['LDDR', 'CPDR', 'INDR', 'OTDR']][y - 4][z]
            once = ['ldi_();' if dirn > 0 else 'ldd_();', 'cpi_(%d);' % dirn, 'ini_(%d);' % dirn, 'outi_(%d);' % dirn][z]
            cont = ['BC', 'BC && !(rF&FZ)', 'rB', 'rB'][z]
            base_n = [5, 4, 5, 5][z]
            if rep:
                tm = once + ' while(%s){ cyc+=1; if(cyc>=ev_cyc) Z_JUMP(@ADDR); R_ADD(2); cyc+=%d; %s }' % (cont, base_n, once)
                e = E(nm, [], 16, tm, override=base_n)
            else:
                e = E(nm, [], 16, once, override=base_n)
        if e is None:
            e = E('NOP*', [], 8, '')
        e.m1 = 2
        t[op] = e
    return t


def check_writes(tmpl):
    return any(k in tmpl for k in ('WR(', 'WR16', 'PUSH16', 'ldi_', 'ldd_', 'ini_', 'rrd_', 'rld_'))


def layout_code(layout):
    return {(): 0, ('n',): 1, ('nn',): 2, ('d',): 3, ('d', 'n'): 4}[tuple(layout)]


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'


def interp_body(e, addr_expr='ipc'):
    """C body for interpreter: operands already fetched into n/nn/d."""
    s = e.tmpl
    s = s.replace('@NN', 'nn').replace('@N', 'n').replace('@D', 'd').replace('@PC', 'pc')
    s = s.replace('@ADDR', addr_expr).replace('@JR', '(uint16_t)(pc+d)').replace('@X', str(e.nops_x()))
    return s


def fetch_code(layout):
    c = []
    for k in layout:
        if k == 'n': c.append('uint8_t n=FETCH();')
        elif k == 'nn': c.append('uint16_t nn=FETCH(); nn|=(uint16_t)(FETCH()<<8);')
        elif k == 'd': c.append('int8_t d=(int8_t)FETCH();')
    return ' '.join(c)


def main(out):
    base = base_table()
    dd = base_table('IX'); fd = base_table('IY')
    cb = cb_table(); ddcb = cb_table('IX'); fdcb = cb_table('IY')
    ed = ed_table()
    # ---- interpreter
    L = []
    w = L.append
    w('/* Generated by gen_z80.py - do not edit. */')
    w('#include "z80.h"')
    w('static inline uint8_t fetch_pc(void){ uint8_t v=RD(pc); pc=(uint16_t)(pc+1); return v; }')
    w('#define FETCH() fetch_pc()')
    w('#define Z_JUMP(t) do { pc = (uint16_t)(t); return; } while (0)')
    w('static void ex_cb(uint16_t ipc){ uint8_t op=FETCH(); R_ADD(1); switch(op){')
    for op in range(256):
        e = cb[op]
        w(' case 0x%02X: { cyc+=%d; %s } break;' % (op, e.nops(), interp_body(e)))
    w(' } (void)ipc; }')
    for ix, tb, tcb in (('IX', dd, ddcb), ('IY', fd, fdcb)):
        w('static void ex_%scb(uint16_t ipc){ int8_t d=(int8_t)FETCH(); uint8_t op=FETCH(); switch(op){' % ix.lower())
        for op in range(256):
            e = tcb[op]
            w(' case 0x%02X: { cyc+=%d; %s } break;' % (op, e.nops(), interp_body(e)))
        w(' } (void)ipc; (void)d; }')
        w('static void ex_%s(uint16_t ipc){ uint8_t op=RD(pc); switch(op){' % ix.lower())
        for op in range(256):
            if op == 0xCB:
                w(' case 0xCB: pc++; R_ADD(1); ex_%scb(ipc); return;' % ix.lower())
                continue
            if op not in tb: continue
            e = tb[op]
            w(' case 0x%02X: { pc++; R_ADD(1); %s cyc+=%d; %s } return;' % (op, fetch_code(e.layout), e.nops(), interp_body(e)))
        w(' default: cyc+=1; return; /* prefix ignored */ } }')
    w('static void ex_ed(uint16_t ipc){ uint8_t op=FETCH(); R_ADD(1); switch(op){')
    for op in range(256):
        e = ed[op]
        w(' case 0x%02X: { %s cyc+=%d; %s } break;' % (op, fetch_code(e.layout), e.nops(), interp_body(e)))
    w(' } }')
    w('void interp_one(void){ uint16_t ipc=pc; uint8_t op=FETCH(); R_ADD(1); switch(op){')
    for op in range(256):
        if op == 0xCB: w(' case 0xCB: ex_cb(ipc); return;'); continue
        if op == 0xED: w(' case 0xED: ex_ed(ipc); return;'); continue
        if op == 0xDD: w(' case 0xDD: ex_ix(ipc); return;'); continue
        if op == 0xFD: w(' case 0xFD: ex_iy(ipc); return;'); continue
        e = base[op]
        w(' case 0x%02X: { %s cyc+=%d; %s } return;' % (op, fetch_code(e.layout), e.nops(), interp_body(e)))
    w(' } (void)ipc; }')
    open(os.path.join(out, 'z80_interp.c'), 'w').write('\n'.join(L) + '\n')

    # ---- tables for the recompiler
    T = []
    w = T.append
    w('/* Generated by gen_z80.py - do not edit. */')
    w('#include "z80_tables.h"')

    def emit_table(name, tb, prefixed_valid=None):
        w('const ZOp %s[256] = {' % name)
        for op in range(256):
            e = tb.get(op)
            if e is None:
                w(' {0},')
                continue
            w(' {1,%d,%d,%d,%d,%d,%d,%d,%s,%s},' % (layout_code(e.layout), e.nops(), e.nops_x(), e.flow, 1 if e.cond else 0,
                                                1 if check_writes(e.tmpl) else 0, e.m1, c_str(e.name), c_str(e.tmpl)))
        w('};')
    emit_table('zt_base', base)
    emit_table('zt_cb', cb)
    emit_table('zt_ed', ed)
    emit_table('zt_dd', dd)
    emit_table('zt_fd', fd)
    emit_table('zt_ddcb', ddcb)
    emit_table('zt_fdcb', fdcb)
    open(os.path.join(out, 'z80_tables.c'), 'w').write('\n'.join(T) + '\n')
    n = sum(len(t) for t in (base, cb, ed, dd, fd, ddcb, fdcb))
    print('opcodes described:', n)


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else '.')
