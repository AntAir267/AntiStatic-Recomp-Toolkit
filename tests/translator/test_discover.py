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
    print('%-58s %s' % (name, 'ok' if ok else 'WRONG (data_at %r, want %r)' % (got, want)))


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
print('%d wrong' % fails)
sys.exit(1 if fails else 0)
