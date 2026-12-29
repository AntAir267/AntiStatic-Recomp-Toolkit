/* tests/win_eh: the registered tables (runtime/rewrite/regtable.h) in a Windows build: three entries here, two in
   tables2.c, all found between the ends and nothing else. entry() returns 0, or how it went wrong. */
#include <stdint.h>
#include "regtable.h"
#include "tables.h"
int _fltused;
REGTABLE_DEFINE(Entry, test_table, ".rwtt");
REGTABLE_DECLARE(Entry, none_table);
REGTABLE_DEFINE(Entry, none_table, ".rwnn");
ADD(1); ADD(2); ADD(4);
__declspec(dllexport) uint32_t entry(uint32_t which)
{
    uint32_t n = 0, seen = 0, none = 0;
    (void)which;
    for (const Entry *e = REGTABLE_FIRST(test_table); e < REGTABLE_END(test_table); e++) { n++; seen |= *e->value; }
    for (const Entry *e = REGTABLE_FIRST(none_table); e < REGTABLE_END(none_table); e++) none++;
    return n == 5 && seen == 31 && !none ? 0 : 0x10000u | none << 12 | n << 8 | seen;
}
