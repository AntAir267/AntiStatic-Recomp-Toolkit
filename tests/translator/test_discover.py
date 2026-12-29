"""Unit checks of translator/discover.py's data/code rules on hand-made bytes (no game code).
Run: python3 tests/translator/test_discover.py (make translatortest)."""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'translator'))
import discover  # noqa: E402
import x86       # noqa: E402

BASE = 0x10001000


class Mod:
    fixups = [BASE + 0xf00]          # a relocated module (the string rule only applies in one)


class Img:
    def __init__(self, code):
        self.mem = bytes(code) + bytes(0x1000 - len(code))
        self.reloc_sites = {BASE + 0xf00}

    def in_text(self, a):
        return BASE <= a < BASE + len(self.mem)

    def bytes(self, a, n):
        o = a - BASE
        return self.mem[max(o, 0):max(o, 0) + n] if self.in_text(a) else b''

    def u8(self, a):
        return self.mem[a - BASE]

    def module_at(self, a):
        return Mod()


def call_to(at, target):
    return b'\xe8' + struct.pack('<i', target - (at + 5))


def data(code):
    img = Img(code)
    return discover.data_at(img, x86.Decoder(img), BASE)


fails = 0


def check(name, got, want):
    global fails
    ok = got == want
    fails += not ok
    print('%-58s %s' % (name, 'ok' if ok else 'WRONG (got %r, want %r)' % (got, want)))


F = BASE + 0x800                     # a function the calls go to
# MSVC's `push esi; push 978h; call f; mov esi, eax; add esp, 4; test esi, esi` reads "Vhx\t"
c = b'\x56\x68\x78\x09\x00\x00' + call_to(BASE + 6, F) + b'\x8b\xf0\x83\xc4\x04\x85\xf6\xc3'
check('push esi; push 978h; call f  (Bloodlines client.dll)', data(c), False)
# the same with another register and an argument: push edi; push 7a7aah; call f; pop ecx
c = b'\x57\x68\x7a\x7a\x00\x00' + call_to(BASE + 6, F) + b'\x59\xc3'
check('push edi; push 7a7ah; call f; pop ecx', data(c), False)
# real strings stay data
check('"Vhx\\t" then padding', data(b'Vhx\t\x00' + b'\x00' * 16), True)
check('"CLSID" then padding', data(b'CLSID\x00\x00\x00'), True)
# real strings followed at once by a real call stay data (Astra's second review): "help" decodes as
# `push 706c65h`, UTF-16 as a push and adds, "0000" as xors
check('"help" then a call', data(b'help\x00' + call_to(BASE + 5, F) + b'\xc3'), True)
check('"help" and padding, then a call', data(b'help\x00\x00\x00' + call_to(BASE + 7, F) + b'\xc3'), True)
check('UTF-16 "hide" then a call', data('hide'.encode('utf-16le') + b'\x00\x00' + call_to(BASE + 10, F) + b'\xc3'), True)
check('"0000" NUL opening an add, then a call', data(b'0000\x00\xc0' + call_to(BASE + 6, F) + b'\xc3'), True)
check('"Whee" (push edi; push imm) without a call after', data(b'Whee\x00' + b'\x00' * 8), True)
check('"White" then a call and ret (no argument taken back)', data(b'White\x00' + call_to(BASE + 6, F) + b'\xc3'), True)
check('"White" then call f; ret; pop ecx (a ret first)', data(b'White\x00' + call_to(BASE + 6, F) + b'\xc3\x59'), True)
check('push esi; push 978h; call f; ret (no argument taken back)',
      data(b'\x56\x68\x78\x09\x00\x00' + call_to(BASE + 6, F) + b'\xc3'), True)
# a call out of the code section is no evidence
check('push esi; push 978h; call (out of the code section)',
      data(b'\x56\x68\x78\x09\x00\x00' + call_to(BASE + 6, BASE + 0x100000) + b'\xc3'), True)
# a jump before any call
check('"Vhx\\t" decoding into a jump first', data(b'\x56\x68\x78\x09\x00\x00\xeb\x00\xc3'), True)
# two register pushes were already code (62d538b), unchanged
check('push ebx; push esi; push edi; push 0 ("SVWj")', data(b'SVWj\x00' + call_to(BASE + 6, F) + b'\xc3'), False)


# ---- after_terminator: a function another one jumps to, behind VC6/VC7's nop padding
class Seen:
    def __init__(self, code):
        self.pe = Img(code)
        self.dec = x86.Decoder(self.pe)
        self.table_ends = ()


def behind(code, at, pointed=False):
    s = Seen(code)
    s.pe.data_pointers = {BASE + at} if pointed else set()
    return discover.Discovery.after_terminator(s, BASE + at)


body = b'\x8b\x44\x24\x04\xc3'                 # mov eax, [esp+4]; ret
check('ret; nops to 16; a function', behind(b'\x33\xc0\xc3' + b'\x90' * 13 + body, 16), True)
check('ret; 15 nops; a function', behind(b'\xc3' + b'\x90' * 15 + body, 16), True)
check('code falling through nops to 16', behind(b'\x33\xc0\x41' + b'\x90' * 13 + body, 16), False)
ex = b'\xc3\x6a\x00' + call_to(BASE + 3, F)         # ret; push 0; call exit
check('call; nops to 16; a function a vtable names', behind(ex + b'\x90' * 8 + body, 16, True), True)
check('call; nops to 16; no pointer to it (a loop)', behind(ex + b'\x90' * 8 + body, 16), False)
check('call; the pointer, but no padding', behind(b'\x90' * 8 + ex + body, 16, True), False)
check('ret; nops, but not to 16', behind(b'\x33\xc0\xc3' + b'\x90' * 9 + body, 12), False)


# ---- eh._gs_stub_start: a /GS function's exception handler stub, from its `mov eax, FuncInfo`
import eh        # noqa: E402

CHECK = BASE + 0x900                 # __security_check_cookie


def gs(code, target=CHECK, second=None):
    """The stub's start in code (offset), its `mov eax` right after code; CALL / CALL2: calls to the check"""
    code = code.replace(b'CALL2', call_to(BASE + 0x40 + code.index(b'CALL2'), second or target)) if b'CALL2' in code else code
    code = code.replace(b'CALL!', call_to(BASE + 0x40 + code.index(b'CALL!'), target))
    r = eh._gs_stub_start(Img(b'\xcc' * 0x40 + code + b'\xb8\x00\x20\x00\x10\xe9\x00\x00\x00\x00'), BASE + 0x40 + len(code))
    return r and r - BASE - 0x40


edx, lea, chk = b'\x8b\x54\x24\x08', b'\x8d\x42\x0c', b'\x8b\x4a\xe8\x33\xc8CALL!'
chk2 = b'\x8b\x4a\xfc\x33\xc8CALL2'
check('/GS stub, one cookie', gs(edx + lea + chk), 0)
check('/GS stub, lea eax, [edx]', gs(edx + b'\x8d\x02' + chk), 0)
check('/GS stub, 32-bit offsets', gs(edx + b'\x8d\x82\x00\xff\xff\xff\x8b\x8a\xf0\xfe\xff\xff\x33\xc8CALL!'), 0)
check('/GS stub, xor ecx, eax as 31 C1', gs(edx + lea + b'\x8b\x4a\xe8\x31\xc1CALL!'), 0)
check('/GS stub, two cookies', gs(edx + lea + chk + chk2), 0)
check('/GS stub, two cookies, add eax between', gs(edx + lea + chk + b'\x83\xc0\x10' + chk2), 0)
check('/GS stub behind other code', gs(b'\x33\xc0\xc3' + edx + lea + chk), 3)
check('plain stub', gs(b'\x33\xc0\xc3\xcc\xcc' + b'\x90' * 16 + b'CALL!'), None)
check('code before a plain stub: mov edx, [esp+8]; mov ecx, edx; call', gs(b'\x90' * 12 + edx + b'\x8b\xcaCALL!'), None)
check('... mov edx, [esp+8]; lea; xor; add; call', gs(b'\x90' * 8 + edx + lea + b'\x33\xc8\x83\xc0\x04CALL!'), None)
check('two calls to different functions', gs(edx + lea + chk + chk2, second=BASE + 0xa00), None)
check('a call out of the code section', gs(edx + lea + chk, target=BASE + 0x100000), None)


# ---- eh.unnamed_handlers: exception tables of a statically linked runtime's handlers no one named
class EhImg(Img):
    def __init__(self, code):
        super().__init__(code)
        self.modules = [self]

    def text_ranges(self):
        return [(BASE, BASE + 0xc00)]

    def in_text(self, a):
        return BASE <= a < BASE + 0xc00

    def bytes(self, a, n):
        return self.mem[a - BASE:a - BASE + n]

    def u32(self, a):
        if not BASE <= a <= BASE + 0xffc:
            raise IndexError(a)
        return struct.unpack_from('<I', self.mem, a - BASE)[0]


CXXH, SEHH, FI, ST = BASE + 0x700, BASE + 0x740, BASE + 0xd00, BASE + 0xe00
ehc = bytearray(0x1000)
ehc[0x10:0x1a] = b'\xb8' + struct.pack('<I', FI) + b'\xe9' + struct.pack('<i', CXXH - (BASE + 0x1a))
ehc[0x40:0x52] = b'\x6a\xff\x68' + struct.pack('<I', ST) + b'\x68' + struct.pack('<I', SEHH) + b'\x64\xa1\x00\x00\x00\x00'
ehc[0xd00:0xd04] = struct.pack('<I', 0x19930520)
ehc[0xe00:0xe0c] = struct.pack('<III', 0xffffffff, 0, BASE + 0x80)
check('handlers not named: both reported', eh.unnamed_handlers(EhImg(ehc), set(), set()), ({CXXH: 1}, {SEHH: 1}))
check('handlers named: nothing', eh.unnamed_handlers(EhImg(ehc), {CXXH}, {SEHH}), ({}, {}))
ehc[0xd00] = 0x21 ^ 0xff
ehc[0xe00] = 0
check('no FuncInfo, no scope table: nothing', eh.unnamed_handlers(EhImg(ehc), set(), set()), ({}, {}))

# ---- eh.throw_functions: a statically linked _CxxThrowException
REC = BASE + 0xd40
thr = bytearray(0x1000)
body = b'\x55\x8b\xec\x83\xec\x20\x8b\x45\x08\x56\x57\x6a\x08\x59\xbe' + struct.pack('<I', REC) + b'\x8d\x7d\xe0\xf3\xa5'
thr[0x100:0x100 + len(body)] = body
check('a copy of eight dwords that are not the record: nothing', eh.throw_functions(EhImg(thr)), set())
thr[0xd40:0xd60] = struct.pack('<8I', 0xe06d7363, 1, 0, 0, 3, 0x19930520, 0, 0)
check('_CxxThrowException found', eh.throw_functions(EhImg(thr)), {BASE + 0x100})
print('%d wrong' % fails)
sys.exit(1 if fails else 0)
