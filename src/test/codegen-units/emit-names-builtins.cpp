#include <assert.h>
#include "frontend/c/builtins-registry.cpp"
int (*pp::builtin_known)(const char *);
bool cc::library_builtin_is_known(const char *name) { (void)name; return false; }
using namespace cc;
int main(void) {
 unsigned count = 0;
 for (int i = 0; builtin_name_get(i); i++) {
  const char *s = builtin_name_get(i);
  int want = !strcmp(s,"__builtin_memcpy") ? CcLibraryKindMemcpy :
             !strcmp(s,"__builtin_memmove") ? CcLibraryKindMemmove :
             !strcmp(s,"__builtin_memset") ? CcLibraryKindMemset :
             !strcmp(s,"__builtin_strcmp") ? CcLibraryKindStrcmp :
             !strcmp(s,"__builtin_fabsl") ? CcLibraryKindFabsl :
             !strcmp(s,"__builtin___memcpy_chk") || !strcmp(s,"__builtin___memmove_chk") ||
             !strcmp(s,"__builtin___memset_chk") || !strcmp(s,"__builtin___strcpy_chk") ||
             !strcmp(s,"__builtin___strcat_chk") || !strcmp(s,"__builtin___strncpy_chk") ||
             !strcmp(s,"__builtin___strncat_chk") ? CcLibraryKindChecked : CcLibraryKindOther;
  assert(builtin_library_kind(i) == want);
  if (want) { count++; assert((builtin_table[i].flags & 1) == (want == CcLibraryKindFabsl)); }
 }
 assert(count == 12);
 return 0;
}
