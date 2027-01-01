/*
 * dump.cpp: -fcxx-dump=WHAT[,WHAT...], the developer outputs of dump.h:
 * their names, the phase each needs, and the selftest.
 */
module;

#include <array>
#include <string_view>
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

static constexpr auto dump_descriptions = std::to_array<DumpDescription>({
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): a row of CPLUSPLUS_DUMPS
#define X(identifier, name, phase, what) {name, DumpPhase::phase, what},
    CPLUSPLUS_DUMPS(X)
#undef X
});

static constexpr size_t dump_description_count = dump_descriptions.size();

} // namespace

DumpPhase DumpRequest::phase() const
{
    DumpPhase deepest = DumpPhase::None;
    for (size_t i = 0; i < dump_description_count; i++)
        if ((outputs & (1u << i)) && dump_descriptions[i].phase > deepest)
            deepest = dump_descriptions[i].phase;
    return deepest;
}

bool dump_request_parse(std::string_view list, DumpRequest &r,
                        std::string_view &bad)
{
    for (;;) {
        const size_t comma = list.find(',');
        std::string_view name = list;
        if (comma != list.npos)
            name.remove_suffix(list.size() - comma);
        bool found = false;
        for (size_t i = 0; i < dump_description_count; i++)
            if (name == dump_descriptions[i].name) {
                r.outputs |= 1u << i;
                found = true;
            }
        if (!found) {
            bad = list;
            return false;
        }
        if (comma == list.npos)
            return true;
        list.remove_prefix(comma + 1);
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
