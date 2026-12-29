/* The tables ports fill by registering (DECOMP, STACKFIX, FNCASE, FCNAME): the linker gathers every object's entries
   into one section. On Linux they lie between its __start_ and __stop_ symbols. Windows' linkers make no such symbols,
   but sort a section's pieces by the text after the $: there they lie between two empty entries, $a and $z, that
   rewrite.c and fncheck.c define (as kernel32.c does for API_NAME) [found by Oddtom: without this a Windows build left every rewrite
   and stack fix out and said nothing].
     REGTABLE(sec, wsec)              the attribute an entry carries (wsec: a section name of Windows')
     REGTABLE_DECLARE(type, sec)      the table, declared
     REGTABLE_DEFINE(type, sec, wsec) its two ends, once in the program
     REGTABLE_FIRST(sec), REGTABLE_END(sec)
   Entries are 8-aligned and a multiple of 8 bytes long, so the pieces join without gaps. */
#pragma once
#ifdef _WIN32
#define REGTABLE(sec, wsec) __attribute__((used, section(wsec "$m"), aligned(8)))
#define REGTABLE_DECLARE(type, sec) extern const type sec##_a, sec##_z
#define REGTABLE_DEFINE(type, sec, wsec) \
    _Static_assert(sizeof(type) % 8 == 0, "a table's entries join without gaps"); \
    const type sec##_a __attribute__((used, section(wsec "$a"), aligned(8))) = {0}; \
    const type sec##_z __attribute__((used, section(wsec "$z"), aligned(8))) = {0}
/* (through an asm: the compiler may not reason that nothing lies behind the one entry it knows) */
#define REGTABLE_AT(end) ({ const __typeof__(end) *at_ = &(end); __asm__("" : "+r"(at_)); at_; })
#define REGTABLE_FIRST(sec) (REGTABLE_AT(sec##_a) + 1)
#define REGTABLE_END(sec) REGTABLE_AT(sec##_z)
#else
#define REGTABLE(sec, wsec) __attribute__((used, section(#sec), aligned(8)))
#define REGTABLE_DECLARE(type, sec) extern const type __start_##sec[] __attribute__((weak)), __stop_##sec[] __attribute__((weak))
#define REGTABLE_DEFINE(type, sec, wsec) _Static_assert(sizeof(type) % 8 == 0, "a table's entries join without gaps")
#define REGTABLE_FIRST(sec) __start_##sec
#define REGTABLE_END(sec) __stop_##sec
#endif
