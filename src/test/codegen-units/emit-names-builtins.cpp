#include <assert.h>
#include "frontend/cplusplus/c/builtins-registry.cpp"
int (*pp::builtin_known)(const char *);
bool cc::library_builtin_is_known(const char *name)
{
    (void)name;
    return false;
}
using cc::LibraryKind;
using cc::builtin_name_get;
using cc::builtin_library_kind;
using cc::builtin_table;
namespace
{
/* the library kind the registry should give a builtin */
LibraryKind expected_kind(const char *s)
{
    if (!strcmp(s, "__builtin_memcpy"))
        return LibraryKind::Memcpy;
    if (!strcmp(s, "__builtin_memmove"))
        return LibraryKind::Memmove;
    if (!strcmp(s, "__builtin_memset"))
        return LibraryKind::Memset;
    if (!strcmp(s, "__builtin_strcmp"))
        return LibraryKind::Strcmp;
    if (!strcmp(s, "__builtin_fabsl"))
        return LibraryKind::Fabsl;
    if (!strcmp(s, "__builtin___memcpy_chk") ||
        !strcmp(s, "__builtin___memmove_chk") ||
        !strcmp(s, "__builtin___memset_chk") ||
        !strcmp(s, "__builtin___strcpy_chk") ||
        !strcmp(s, "__builtin___strcat_chk") ||
        !strcmp(s, "__builtin___strncpy_chk") ||
        !strcmp(s, "__builtin___strncat_chk"))
        return LibraryKind::Checked;
    return LibraryKind::Other;
}
} // namespace
int main()
{
    unsigned count = 0;
    for (int i = 0; builtin_name_get(i); i++) {
        const char *s = builtin_name_get(i);
        LibraryKind want = expected_kind(s);
        assert(builtin_library_kind(i) == want);
        if (want != LibraryKind::Other) {
            count++;
            assert((builtin_table[i].flags & 1) == (want == LibraryKind::Fabsl));
        }
    }
    assert(count == 12);
    return 0;
}
