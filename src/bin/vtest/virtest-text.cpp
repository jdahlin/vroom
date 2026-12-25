/* virtest run in this process on a unit a suite has made (virtest-text.h) */
#include "virtest-text.h"
#include "../virtest/virtest.h"
#include "check.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

int virtest_text(std::initializer_list<const char *> options, const char *text,
                 size_t size, char **printed)
{
    std::array<char *, 16> arguments = {const_cast<char *>("virtest")};
    int count = 1;
    for (const char *option : options)
        arguments[static_cast<size_t>(count++)] = const_cast<char *>(option);
    size_t printed_size = 0;
    FILE *out = open_memstream(printed, &printed_size);
    const int status =
        virtest::run_text(count, arguments.data(), text, size, out, out);
    fclose(out);
    return status;
}

char *function_text(const char *unit, const char *report)
{
    const char *name = strstr(report, ": @f");
    if (!name)
        return text_dup("");
    char *head = text_format("func @f%d %%", atoi(name + 4));
    const char *from = strstr(unit, head);
    free(head);
    if (!from)
        return text_dup("");
    const char *end = strstr(from, "\n}\n");
    return text_format("%.*s", static_cast<int>(end + 3 - from), from);
}

} // namespace vtest_suite
