/* The readers of ELF objects and images for a host that does not run the Linux targets (the suites that use them are
   not built there): each answers that there is nothing to read. */
#include "sema-claims.h"
#include "suite.h"

namespace vtest_suite
{

bool claims_load(const char *)
{
    return false;
}
void claims_check(const char *, const char *, const char *, const char *,
                  const char *, const Array<int> &, Array<ClaimFailure> *,
                  ClaimCounts *)
{
}
char *object_defined_names(const char *)
{
    return nullptr;
}
char *object_all_names(const char *)
{
    return nullptr;
}
char *elf_canonical_text(const char *)
{
    return nullptr;
}
char *elf_section_digest(const char *, const char *)
{
    return nullptr;
}
char *elf_data_text(const char *, bool)
{
    return nullptr;
}
char *elf_summary_text(const char *, bool)
{
    return nullptr;
}
char *object_symbols_text(const char *, const char **why)
{
    *why = "no ELF objects on this host";
    return nullptr;
}
int eh_lsda_snapshot(const char *)
{
    return 2;
}

} // namespace vtest_suite
