/*
 * dump.cpp: -fcxx-dump=WHAT[,WHAT...], the developer outputs of dump.h:
 * their names, the phase each needs, and the selftest.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {
#include "dump.h"

namespace cplusplus
{

namespace
{

struct DumpDescription {
    const char *name;
    DumpPhase phase;
    const char *what;
};

static constexpr DumpDescription dump_descriptions[] = {
#define X(identifier, name, phase, what) {name, DumpPhase::phase, what},
    CPLUSPLUS_DUMPS(X)
#undef X
};

static constexpr size_t dump_description_count =
    sizeof dump_descriptions / sizeof *dump_descriptions;

} // namespace

DumpPhase DumpRequest::phase() const
{
    DumpPhase deepest = DumpPhase::None;
    for (size_t i = 0; i < dump_description_count; i++)
        if ((outputs & (1u << i)) && dump_descriptions[i].phase > deepest)
            deepest = dump_descriptions[i].phase;
    return deepest;
}

bool dump_request_parse(const char *list, DumpRequest &r, const char **bad)
{
    const char *s = list;
    for (;;) {
        const char *comma = strchr(s, ',');
        size_t n = strlen(s);
        if (comma)
            n = static_cast<size_t>(comma - s);
        bool found = false;
        for (size_t i = 0; i < dump_description_count; i++)
            if (strlen(dump_descriptions[i].name) == n &&
                !memcmp(dump_descriptions[i].name, s, n)) {
                r.outputs |= 1u << i;
                found = true;
            }
        if (!found) {
            *bad = s;
            return false;
        }
        if (!comma)
            return true;
        s = comma + 1;
    }
}

void dump_help(common::Buffer *out)
{
    common::buffer_string_append(
        out, "vcc -x c++ -fsyntax-only -fcxx-dump=WHAT[,WHAT...] FILE: the C++ "
             "front end's developer outputs on stdout, in this order\n"
             "(-fcxx-phase4-diagnostics-only: no phase 7 diagnostics; "
             "-fcxx-debug-fallbacks: the parser reports what it keeps as "
             "tokens)\n");
    for (const auto &dump_description : dump_descriptions) {
        common::buffer_string_append(out, "  ");
        common::buffer_string_append(out, dump_description.name);
        /* the descriptions start in one column */
        for (size_t width = strlen(dump_description.name); width < 20; width++)
            common::buffer_string_append(out, " ");
        common::buffer_string_append(out, " ");
        common::buffer_string_append(out, dump_description.what);
        common::buffer_string_append(out, "\n");
    }
}

bool dump_selftest(common::Buffer *out)
{
    bool ok = dump_parsing_selftest(out);
    if (ok)
        common::buffer_string_append(out, "selftest: ok\n");
    return ok;
}

} // namespace cplusplus

} // extern "C++"
