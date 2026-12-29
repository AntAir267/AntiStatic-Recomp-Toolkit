/* tests/win_eh: the shape of a translated function a C++ catch goes on in (translator/codegen.py: a wrapper with the
   record, the body out of line with the __builtin_setjmp), under Clang for 64-bit Windows. Its caller puts known
   values in every register Windows' calling convention keeps and looks at them afterwards. No C library: run.py runs
   it in Unicorn. entry() returns a bit mask: 1 xmm6-15 changed, 2 rbx/rsi/rdi/r12-r15 changed, 4 the body's own
   locals wrong after the resume, 8 the resume never came. */
#include "cpu.h"

static EHFrame *top;
static volatile int resumed, locals_bad;
int _fltused;

__attribute__((noinline)) static void thrower(volatile uint32_t *depth)
{
    volatile uint32_t pad[24];
    for (int i = 0; i < 24; i++) pad[i] = *depth + (uint32_t)i;
    if (*depth) { *depth -= 1; thrower(depth); }
    __builtin_longjmp(top->jb, 1);
}

#define BODY(n, align) \
__attribute__((noinline)) static void body_##n(EHFrame *eh_) \
{ \
    volatile uint32_t local[n] align; \
    volatile uint32_t depth = 3; \
    for (int i = 0; i < n; i++) local[i] = 0x1000u + (uint32_t)i; \
    if (__builtin_setjmp(eh_->jb)) { \
        resumed++; \
        for (int i = 0; i < n; i++) if (local[i] != 0x1000u + (uint32_t)i) locals_bad++; \
        return; \
    } \
    __asm__ volatile("pcmpeqd %%xmm6, %%xmm6\n\tmovdqa %%xmm6, %%xmm7\n\tmovdqa %%xmm6, %%xmm8\n\tmovdqa %%xmm6, %%xmm9\n\t" \
                     "movdqa %%xmm6, %%xmm10\n\tmovdqa %%xmm6, %%xmm11\n\tmovdqa %%xmm6, %%xmm12\n\tmovdqa %%xmm6, %%xmm13\n\t" \
                     "movdqa %%xmm6, %%xmm14\n\tmovdqa %%xmm6, %%xmm15\n\t" \
                     "movq $-1, %%rbx\n\tmovq $-1, %%rsi\n\tmovq $-1, %%rdi\n\tmovq $-1, %%r12\n\tmovq $-1, %%r13\n\tmovq $-1, %%r14\n\tmovq $-1, %%r15" \
                     ::: "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15", \
                         "rbx", "rsi", "rdi", "r12", "r13", "r14", "r15"); \
    thrower(&depth); \
} \
__attribute__((noinline)) void owner_##n(void) \
{ \
    EHFrame f; \
    f.next = top; \
    top = &f; \
    body_##n(&f); \
    top = f.next; \
}
BODY(1, )
BODY(16, )
BODY(64, __attribute__((aligned(32))))      /* the frame aligned: Clang may use a base pointer besides rbp */
BODY(300, )

/* calls fn with known values in the kept registers; out: what they are afterwards (its own caller gets its values back) */
void call_with(void (*fn)(void), uint64_t *in, uint64_t *out);
__asm__(".globl call_with\ncall_with:\n"
        "push %rbx\npush %rsi\npush %rdi\npush %r12\npush %r13\npush %r14\npush %r15\npush %rbp\nsub $0xd8, %rsp\n"
        "movdqu %xmm6, 0x30(%rsp)\nmovdqu %xmm7, 0x40(%rsp)\nmovdqu %xmm8, 0x50(%rsp)\nmovdqu %xmm9, 0x60(%rsp)\nmovdqu %xmm10, 0x70(%rsp)\nmovdqu %xmm11, 0x80(%rsp)\nmovdqu %xmm12, 0x90(%rsp)\nmovdqu %xmm13, 0xa0(%rsp)\nmovdqu %xmm14, 0xb0(%rsp)\nmovdqu %xmm15, 0xc0(%rsp)\n"
        "mov %r8, 0x28(%rsp)\nmov %rcx, %rax\n"
        "movdqu 0x00(%rdx), %xmm6\nmovdqu 0x10(%rdx), %xmm7\nmovdqu 0x20(%rdx), %xmm8\nmovdqu 0x30(%rdx), %xmm9\n"
        "movdqu 0x40(%rdx), %xmm10\nmovdqu 0x50(%rdx), %xmm11\nmovdqu 0x60(%rdx), %xmm12\nmovdqu 0x70(%rdx), %xmm13\n"
        "movdqu 0x80(%rdx), %xmm14\nmovdqu 0x90(%rdx), %xmm15\n"
        "mov 0xa0(%rdx), %rbx\nmov 0xa8(%rdx), %rsi\nmov 0xb0(%rdx), %rdi\nmov 0xb8(%rdx), %r12\n"
        "mov 0xc0(%rdx), %r13\nmov 0xc8(%rdx), %r14\nmov 0xd0(%rdx), %r15\n"
        "call *%rax\n"
        "mov 0x28(%rsp), %r8\n"
        "movdqu %xmm6, 0x00(%r8)\nmovdqu %xmm7, 0x10(%r8)\nmovdqu %xmm8, 0x20(%r8)\nmovdqu %xmm9, 0x30(%r8)\n"
        "movdqu %xmm10, 0x40(%r8)\nmovdqu %xmm11, 0x50(%r8)\nmovdqu %xmm12, 0x60(%r8)\nmovdqu %xmm13, 0x70(%r8)\n"
        "movdqu %xmm14, 0x80(%r8)\nmovdqu %xmm15, 0x90(%r8)\n"
        "mov %rbx, 0xa0(%r8)\nmov %rsi, 0xa8(%r8)\nmov %rdi, 0xb0(%r8)\nmov %r12, 0xb8(%r8)\n"
        "mov %r13, 0xc0(%r8)\nmov %r14, 0xc8(%r8)\nmov %r15, 0xd0(%r8)\n"
        "movdqu 0x30(%rsp), %xmm6\nmovdqu 0x40(%rsp), %xmm7\nmovdqu 0x50(%rsp), %xmm8\nmovdqu 0x60(%rsp), %xmm9\nmovdqu 0x70(%rsp), %xmm10\nmovdqu 0x80(%rsp), %xmm11\nmovdqu 0x90(%rsp), %xmm12\nmovdqu 0xa0(%rsp), %xmm13\nmovdqu 0xb0(%rsp), %xmm14\nmovdqu 0xc0(%rsp), %xmm15\n"
        "add $0xd8, %rsp\npop %rbp\npop %r15\npop %r14\npop %r13\npop %r12\npop %rdi\npop %rsi\npop %rbx\nret\n");

/* which: 0-3, the owner with 1, 16, 64 (32-aligned) or 300 words of locals */
__declspec(dllexport) uint32_t entry(uint32_t which)
{
    static uint64_t in[27], out[27];
    void (*const fns[4])(void) = {owner_1, owner_16, owner_64, owner_300};
    for (uint32_t i = 0; i < 27; i++) in[i] = 0x1122334455660000ull + i, out[i] = 0;
    resumed = locals_bad = 0;
    call_with(fns[which & 3], in, out);
    uint32_t r = 0;
    for (uint32_t i = 0; i < 27; i++) if (in[i] != out[i]) r |= i < 20 ? 1u : 2u;
    if (locals_bad) r |= 4;
    if (resumed != 1) r |= 8;
    return r;
}
