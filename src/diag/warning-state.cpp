/* The warning state: `#pragma diagnostic`, the -W options and each warning's level. */
module;

#include <string_view>
#include <array>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module diag;

import :internal;

extern "C++" {

namespace diag
{

/* ---------------- #pragma clang/GCC diagnostic ---------------- */

/* the nodes, and the transitions, a unit can have */
static constexpr uint32_t pragma_table_max = 4096;

/* a new state at loc (the current one + node n, or a popped one) */
static void pragma_state_push(diag::Engine *engine, uint32_t st, uint32_t loc)
{
    if (!engine->pragma_transitions)
        engine->pragma_transitions =
            static_cast<decltype(engine->pragma_transitions)>(
                common::region_alloc(engine->memory,
                                     pragma_table_max *
                                         sizeof(*engine->pragma_transitions)));
    if (engine->pragma_transition_count < pragma_table_max)
        engine->pragma_transitions[engine->pragma_transition_count].loc = loc,
        engine->pragma_transitions[engine->pragma_transition_count++].st = st;
    engine->pragma_state = st;
}

/* "push", "pop", "ignored|warning|error|fatal \"-Wflag\"" (after "clang diagnostic") */
void pragma_handle(diag::Engine *engine, const char *q, const char *e,
                   uint32_t loc)
{
    struct Word {
        std::string_view text;
        diag::Severity severity;
    };
    static constexpr auto words = std::to_array<Word>(
        {{.text = "ignored", .severity = diag::Severity::Ignored},
         {.text = "warning", .severity = diag::Severity::Warning},
         {.text = "error", .severity = diag::Severity::Error},
         {.text = "fatal", .severity = diag::Severity::Fatal}});
    size_t n = 0;
    const Word *act = nullptr;

    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    for (n = 0; q + n < e && ((q[n] >= 'a' && q[n] <= 'z') || q[n] == '_'); n++)
        ;
    if (n == 4 && !memcmp(q, "push", 4)) {
        if (engine->pragma_stack_depth < 64)
            engine->pragma_stack[engine->pragma_stack_depth++] =
                engine->pragma_state;
        return;
    }
    if (n == 3 && !memcmp(q, "pop", 3)) {
        if (engine
                ->pragma_stack_depth) /* (clang: "pragma diagnostic pop could not pop, no matching push") */
            pragma_state_push(
                engine, engine->pragma_stack[--engine->pragma_stack_depth],
                loc);
        return;
    }
    for (const Word &word : words)
        if (word.text == std::string_view(q, n))
            act = &word;
    if (!act)
        return;
    q += n;
    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    if (q + 3 >= e || q[0] != '"' || q[1] != '-' || q[2] != 'W')
        return;
    q += 3;
    for (n = 0; q + n < e && q[n] != '"'; n++)
        ;
    const std::string_view name(q, n);
    if (name.starts_with("no-"))
        return;
    if (!engine->pragma_nodes) {
        engine->pragma_nodes =
            static_cast<diag::PragmaNode *>(common::region_alloc(
                engine->memory,
                pragma_table_max * sizeof(*engine->pragma_nodes)));
        engine->pragma_nodes[0] = {};
        engine->pragma_node_count = 1;
    }
    if (engine->pragma_node_count == pragma_table_max)
        return;
    diag::WarningGroup group = diag::warning_group_find(name);
    if (group.row == diag::WarningGroup::no_row) {
        /* (the pragma's text does not stay) */
        char *kept = static_cast<char *>(
            common::region_alloc(engine->memory, name.size() + 1));
        memcpy(kept, name.data(), name.size());
        group.name = {kept, name.size()};
    }
    engine->pragma_nodes[engine->pragma_node_count] = {
        .prev = engine->pragma_state,
        .severity = act->severity,
        .group = group};
    engine->pragma_enabling_count += act->severity != diag::Severity::Ignored;
    pragma_state_push(engine, engine->pragma_node_count++, loc);
}

/* the state at loc: the last transition before it in its file, else the one its file was
   entered in (clang's DiagStateMap) */
static uint32_t pragma_state_at(const diag::Engine *engine, uint32_t loc)
{
    diag::SourceFile e{};

    if (!engine->source->file(engine->source_context, loc, &e) ||
        loc - e.location_base > e.lex_file->size)
        return engine->pragma_state;
    for (uint32_t i = engine->pragma_transition_count; i-- > 0;)
        if (engine->pragma_transitions[i].loc >= e.location_base &&
            engine->pragma_transitions[i].loc < loc)
            return engine->pragma_transitions[i].st;
    return e.pragma_state;
}

/* a state the file changed holds in the includer from the #include on (clang) */
void pragma_file_end(diag::Engine *engine, uint32_t included_from)
{
    if (included_from &&
        engine->pragma_state != pragma_state_at(engine, included_from + 1))
        pragma_state_push(engine, engine->pragma_state, included_from + 1);
}

diag::Severity severity_at(const diag::Engine *engine,
                           const diag::Nature &nature, uint32_t loc)
{
    if (engine->pragma_transition_count && loc != UINT32_MAX) [[unlikely]]
        for (uint32_t s = pragma_state_at(engine, loc); s;
             s = engine->pragma_nodes[s].prev)
            if (diag::group_reaches(engine->pragma_nodes[s].group, nature))
                return diag::pragma_severity(engine->policy, nature,
                                             engine->pragma_nodes[s].severity);
    return diag::policy_severity(engine->policy, nature);
}

bool warning_is_on(const diag::Engine *engine, const diag::Nature &nature)
{
    return diag::policy_severity(engine->policy, nature) !=
           diag::Severity::Ignored;
}

int warning_level(const diag::Engine *engine, const diag::Nature &nature,
                  uint32_t loc)
{
    const diag::Severity severity = diag::severity_at(engine, nature, loc);
    if (severity == diag::Severity::Ignored ||
        (loc != UINT32_MAX && diag::location_is_in_system_header(engine, loc)))
        return -1;
    if (severity == diag::Severity::Warning)
        return diag::LevelWarning;
    return diag::LevelError;
}

/* any #pragma clang diagnostic changed a flag's state: per-location answers can differ */
int pragma_active(const diag::Engine *engine)
{
    return engine->pragma_transition_count != 0;
}

const uint32_t *warning_enabled_count_reference(const diag::Engine *engine)
{
    return &engine->pragma_enabling_count;
}

bool warning_report(diag::Engine *engine, const diag::Nature &nature,
                    const diag::Info *di, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    const int level = diag::warning_level(engine, nature, di->loc);
    va_list ap{};

    if (level < 0)
        return false;
    va_start(ap, fmt);
    diag::Record *d = diag::record_begin_va(engine, level, di->loc, fmt, ap);
    va_end(ap);
    diag::record_nature_set(d, nature);
    record_info_add(engine, d, *di);
    diag::record_emit(engine, d);
    return true;
}

} // namespace diag

} // extern "C++"
