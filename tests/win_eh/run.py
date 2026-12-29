#!/usr/bin/env python3
"""tests/win_eh: two things Zig's Clang does its own way for 64-bit Windows, checked at each optimisation level in
Unicorn (no Windows needed):
  setjmp.c   a function resumed after a caught exception (runtime/cpu/cpu.h, EHFrame) has its locals, and gives its
             caller the registers back
  tables.c   the tables ports register in (runtime/rewrite/regtable.h) are whole
  ZIG=<zig> PYTHON -> tests/win_eh/run.py [--plain]     --plain: without cpu.h's correction of __builtin_setjmp
Prints a line a case, then "win_eh: ok" (exit 0) or how many failed (exit 1)."""
import os, shutil, struct, subprocess, sys
from unicorn import Uc, UcError, UC_ARCH_X86, UC_MODE_64
from unicorn import x86_const as X

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
B = 'build/win_eh'
os.makedirs(B, exist_ok=True)
plain = '--plain' in sys.argv
STACK, STOP = 0x10000000, 0x20000000

def load(path):
    d = open(path, 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    nsec, optsize = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
    opt = pe + 24
    base, size = struct.unpack_from('<Q', d, opt + 24)[0], struct.unpack_from('<I', d, opt + 56)[0]
    start = struct.unpack_from('<I', d, opt + 16)[0]
    uc = Uc(UC_ARCH_X86, UC_MODE_64)
    uc.mem_map(base, (size + 0xffff) & ~0xffff)
    for k in range(nsec):
        s = opt + optsize + 40 * k
        va, rs, ro = struct.unpack_from('<III', d, s + 12)
        uc.mem_write(base + va, d[ro:ro + rs])
    uc.mem_map(STACK, 0x100000)
    uc.mem_map(STOP, 0x1000)
    return uc, base + start

ZIG = os.environ.get('ZIG') or shutil.which('zig') or sys.exit('win_eh: ZIG=<zig>, please')
# -nostdlib takes the C library's headers away too: named here (cpu.h asks for string.h)
HEADERS = os.path.join(os.path.dirname(os.path.realpath(ZIG)), 'lib', 'libc', 'include', 'any-windows-any')

def build(opt, name, sources, more=()):
    exe = '%s/%s%s%s.exe' % (B, name, opt, '_plain' if plain else '')
    cmd = [ZIG, 'cc', '-target', 'x86_64-windows-gnu', '-std=gnu11', opt, '-fno-strict-aliasing', '-w',
           '-fno-stack-protector', '-fno-sanitize=all', '-Iruntime/cpu', '-Iruntime/win32', '-Iruntime/rewrite', '-isystem', HEADERS, '-nostdlib',
           '-Wl,--entry=entry', '-Wl,--gc-sections', *sources, '-o', exe, *more]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-3000:])
        sys.exit('win_eh: %s did not build' % name)
    return exe

def run(exe, arg):
    """entry(arg)'s answer, or why there is none"""
    uc, start = load(exe)
    sp = STACK + 0xff000 - 8
    uc.mem_write(sp, struct.pack('<Q', STOP))
    uc.reg_write(X.UC_X86_REG_RSP, sp)
    uc.reg_write(X.UC_X86_REG_RCX, arg)
    try:
        uc.emu_start(start, STOP, count=2000000)
    except UcError as e:
        return None, 'crashed: %s at %x' % (e, uc.reg_read(X.UC_X86_REG_RIP))
    at = uc.reg_read(X.UC_X86_REG_RIP)
    return (uc.reg_read(X.UC_X86_REG_EAX), '') if at == STOP else (None, 'never returned (stopped at %x)' % at)

bad = cases = 0
for opt in ('-O0', '-O1', '-O2', '-O3'):
    exe = build(opt, 'setjmp', ['tests/win_eh/setjmp.c'], ['-DCPU_PLAIN_SETJMP'] if plain else [])
    for which, words in enumerate((1, 16, 64, 300)):
        v, why = run(exe, which)
        if v is not None:
            why = ', '.join(t for b, t in ((1, "the caller's xmm6-15 changed"), (2, "the caller's rbx..r15 changed"),
                                           (4, "the function's locals wrong"), (8, 'not resumed once')) if v & b) or 'ok'
        bad += v != 0
        cases += 1
        print('win_eh %s, %d words of locals: %s' % (opt, words, why))
    v, why = run(build(opt, 'tables', ['tests/win_eh/tables.c', 'tests/win_eh/tables2.c']), 0)
    bad += v != 0
    cases += 1
    print('win_eh %s, registered tables: %s' % (opt, why or ('ok' if v == 0 else 'wrong (%x)' % v)))
print('win_eh: ok' if not bad else 'win_eh: %d of %d failed' % (bad, cases))
sys.exit(bad != 0)
