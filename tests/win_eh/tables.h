typedef struct { const char *name; const uint32_t *value; void *unused; } Entry;
REGTABLE_DECLARE(Entry, test_table);
#define ADD(v) \
    static const uint32_t value_##v = v; \
    static const Entry entry_##v REGTABLE(test_table, ".rwtt") = {#v, &value_##v, 0}
