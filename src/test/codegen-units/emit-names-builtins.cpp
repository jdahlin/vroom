#include <assert.h>
#include "frontend/cplusplus/c/builtins-registry.cpp"
int (*pp::builtin_known)(const char *);
bool cc::library_builtin_is_known(const char *name)
{
    (void)name;
    return false;
}
using cc::CcLibraryKindMemcpy;
using cc::CcLibraryKindMemmove;
using cc::CcLibraryKindMemset;
using cc::CcLibraryKindStrcmp;
using cc::CcLibraryKindFabsl;
using cc::CcLibraryKindChecked;
using cc::CcLibraryKindOther;
using cc::builtin_name_get;
using cc::builtin_library_kind;
using cc::builtin_table;
namespace
{
/* the library kind the registry should give a builtin */
int expected_kind(const char *s)
{
    if (!strcmp(s, "__builtin_memcpy"))
        return CcLibraryKindMemcpy;
    if (!strcmp(s, "__builtin_memmove"))
        return CcLibraryKindMemmove;
    if (!strcmp(s, "__builtin_memset"))
        return CcLibraryKindMemset;
    if (!strcmp(s, "__builtin_strcmp"))
        return CcLibraryKindStrcmp;
    if (!strcmp(s, "__builtin_fabsl"))
        return CcLibraryKindFabsl;
    if (!strcmp(s, "__builtin___memcpy_chk") ||
        !strcmp(s, "__builtin___memmove_chk") ||
        !strcmp(s, "__builtin___memset_chk") ||
        !strcmp(s, "__builtin___strcpy_chk") ||
        !strcmp(s, "__builtin___strcat_chk") ||
        !strcmp(s, "__builtin___strncpy_chk") ||
        !strcmp(s, "__builtin___strncat_chk"))
        return CcLibraryKindChecked;
    return CcLibraryKindOther;
}
} // namespace
int main()
{
    unsigned count = 0;
    for (int i = 0; builtin_name_get(i); i++) {
        const char *s = builtin_name_get(i);
        int want = expected_kind(s);
        assert(builtin_library_kind(i) == want);
        if (want) {
            count++;
            assert((builtin_table[i].flags & 1) == (want == CcLibraryKindFabsl));
        }
    }
    assert(count == 12);
    return 0;
}
