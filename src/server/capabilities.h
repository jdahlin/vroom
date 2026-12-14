/* capabilities.h: vccd's capability table, what vcc answers a probe for. */
#ifndef VCC_CAPS_H
#define VCC_CAPS_H

namespace vccd
{

/*
 * Returns how many argv entries the option consumes (1 or 2), or 0 if vcc
 * does not support it; *why is set to the offending option.
 */
int capabilities_cc_option_arity(const char *a, const char *next,
                                 const char **why);
/* 1 if vld supports the option, 0 otherwise */
int capabilities_ld_option_is_accepted(const char *a, const char **why);

} // namespace vccd
#include <stdbool.h>
namespace vccd
{
} // namespace vccd
#include <stddef.h>
namespace vccd
{
/* true if vcc predefines the macro named in "NAME[=VALUE]" */
bool capabilities_macro_is_predefined(const char *def);

/* `vcc --version` and `vld --version`/`-v` output (clang/lld-compatible identity) */
extern const char capabilities_cc_version_text[],
    capabilities_ld_version_text[];
/*
 * A probe's source (stdin) for the assembler or the C compiler:
 * 1 accepted, 0 rejected, -1 not in the table (compile it for real).
 */
int capabilities_as_source_probe(const char *src, size_t n);
int capabilities_c_source_probe(const char *src, size_t n);
/* whether vcc links user-space programs (it has no target libc) */
extern const bool capabilities_can_link;
/* answer to -print-file-name=include */
extern const char capabilities_resource_include[];
/* true if vld refuses the link option a (next: the following argument) */
bool capabilities_ld_option_is_rejected(const char *a, const char *next);

} // namespace vccd
#endif
