#ifndef VCC_BIN_VTEST_COLLECT_H
#define VCC_BIN_VTEST_COLLECT_H
#include "suite.h"

namespace vtest_suite
{
char *directive_text(const char *source, const char *directive);
void words_add(char **list_flags, int *count, const char *text);
int directory_names(const char *dir, const char *suffix, char ***names);
void c_native_flags(const Host &h, const Options &o, Array<char *> *flags,
                    bool hosted);
void runtime_source_add(const Host &h, Case *c);

void collect_vcc(const Host &, const Options &, Collected *);
} // namespace vtest_suite
#endif
