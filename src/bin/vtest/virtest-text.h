/* virtest run in this process on a unit a suite has made */
#pragma once
#include <initializer_list>
#include <stddef.h>

namespace vtest_suite
{

/* virtest on the text with these arguments: its status, and what it printed (malloc'ed) */
int virtest_text(std::initializer_list<const char *> options, const char *text,
                 size_t size, char **printed);
/* the text of the function `@fN` that the report names first (malloc'ed) */
char *function_text(const char *unit, const char *report);

} // namespace vtest_suite
