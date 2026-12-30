/*
 * diagnostics.cpp: [intro.compliance] Implementation compliance:
 * diagnostic messages.
 *
 * [intro.compliance]/2: "If a program contains a violation of any diagnosable
 * rule ..., a conforming implementation shall issue at least one diagnostic
 * message."  [intro.compliance]/8: "Implementations are required to diagnose
 * programs that use such extensions that are ill-formed according to this
 * document."
 *
 * The messages are clang's, word for word (diagnostic-messages.h,
 * generated from its Diagnostic*.td), so that clang's tests and our harnesses
 * can compare them; how severe each one is follows clang's command line
 * (-W<group>, -Wno-<group>, -pedantic, -pedantic-errors, -Werror, -w).
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <bit>
#include <string_view>
#include <utility>
#include "common/hash.h"
#include "diagnostic-groups.h"

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

namespace
{

const DiagnosticDescription &description(DiagnosticId id)
{
    return diagnostic_descriptions[std::to_underlying(id)];
}

/* (find_group's order: gen-cplusplus-data.py writes them sorted) */
constexpr bool groups_are_sorted()
{
    for (size_t i = 1; i < diagnostic_groups.size(); i++)
        if (std::string_view(diagnostic_groups[i - 1].name) >=
            std::string_view(diagnostic_groups[i].name))
            return false;
    return true;
}
static_assert(groups_are_sorted());

Optional<const DiagnosticGroupDescription &> find_group(const char *name,
                                                        size_t length)
{
    /* OPTIMIZATION: every -W option and pragma in force is searched for each
       diagnostic named by its group: not from the first of 1,200 groups */
    const std::string_view wanted(name, length);
    size_t low = 0, high = diagnostic_groups.size();
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (std::string_view(diagnostic_groups[middle].name) < wanted)
            low = middle + 1;
        else
            high = middle;
    }
    if (low < diagnostic_groups.size() &&
        std::string_view(diagnostic_groups[low].name) == wanted)
        return diagnostic_groups[low];
    return none_value;
}

/* whether -W<setting> reaches group: the group itself or one of its
   subgroups, transitively (-Wall reaches -Wcomment through -Wmost) */
bool group_reaches(const char *setting, size_t length, const char *group,
                   unsigned depth)
{
    /* -Weverything: every warning group */
    if (length == 10 && !memcmp(setting, "everything", 10))
        return true;
    if (strlen(group) == length && !memcmp(setting, group, length))
        return true;
    Optional<const DiagnosticGroupDescription &> g =
        find_group(setting, length);
    if (!g || depth > 16)
        return false;
    for (const char *s = g->subgroups; *s;) {
        const char *e = strchr(s, ' ');
        size_t n = strlen(s);
        if (e)
            n = static_cast<size_t>(e - s);
        if (group_reaches(s, n, group, depth + 1))
            return true;
        s += n;
        if (e)
            s++;
    }
    return false;
}

} // namespace

bool diagnostic_group_exists(const char *name)
{
    return static_cast<bool>(find_group(name, strlen(name)));
}

const char *diagnostic_group(DiagnosticId id)
{
    return description(id).nature.group;
}

bool DiagnosticOptions::parse(const char *argument)
{
    group_outcome = {};
    if (!strcmp(argument, "-pedantic") || !strcmp(argument, "-Wpedantic"))
        pedantic = true;
    else if (!strcmp(argument, "-pedantic-errors"))
        pedantic = pedantic_errors = true;
    else if (!strcmp(argument, "-Werror"))
        warnings_as_errors = true;
    else if (!strcmp(argument, "-Wno-error"))
        warnings_as_errors = false;
    else if (!strcmp(argument, "-w"))
        no_warnings = true;
    else if (!strncmp(argument, "-Werror=", 8))
        group_settings.append(
            {.group = argument + 8, .enabled = true, .error = 1});
    else if (!strncmp(argument, "-Wno-error=", 11))
        group_settings.append(
            {.group = argument + 11, .enabled = true, .error = -1});
    else if (!strncmp(argument, "-Wno-", 5))
        group_settings.append(
            {.group = argument + 5, .enabled = false, .error = 0});
    else if (!strncmp(argument, "-W", 2) && argument[2] &&
             !strchr(argument, '='))
        group_settings.append(
            {.group = argument + 2, .enabled = true, .error = 0});
    else
        return false;
    return true;
}

DiagnosticSeverity DiagnosticOptions::severity(DiagnosticId id) const
{
    return severity(description(id).nature, group_outcome[id]);
}

DiagnosticSeverity DiagnosticOptions::severity(const DiagnosticNature &d,
                                               uint8_t &outcome) const
{
    DiagnosticSeverity s{};

    switch (d.mapping) {
    case DefaultMapping::Ignore:
        s = DiagnosticSeverity::Ignored;
        break;
    case DefaultMapping::Warning:
        s = DiagnosticSeverity::Warning;
        break;
    case DefaultMapping::Error:
        s = DiagnosticSeverity::Error;
        break;
    case DefaultMapping::Fatal:
        s = DiagnosticSeverity::Fatal;
        break;
    default:
        if (d.kind == DiagnosticClass::Remark)
            return DiagnosticSeverity::Ignored;
        return DiagnosticSeverity::Note;
    }
    if (d.kind == DiagnosticClass::Error)
        return s;
    bool explicit_setting = false;
    int error = 0;
    if (outcome) {
        s = static_cast<DiagnosticSeverity>((outcome >> 1) & 7);
        explicit_setting = (outcome >> 4) & 1;
        error = ((outcome >> 5) & 3) - 1;
    } else {
        /* (one of no group: -Wno-everything's too) */
        for (const GroupSetting &setting : group_settings)
            if (group_reaches(setting.group, strlen(setting.group), d.group,
                              0)) {
                if (setting.error) {
                    /* -Werror=x also enables x; -Wno-error=x only demotes */
                    error = setting.error;
                    if (error > 0 && s == DiagnosticSeverity::Ignored)
                        s = DiagnosticSeverity::Warning;
                    continue;
                }
                explicit_setting = true;
                if (!setting.enabled)
                    s = DiagnosticSeverity::Ignored;
                else if (s == DiagnosticSeverity::Ignored)
                    s = DiagnosticSeverity::Warning;
            }
        outcome =
            static_cast<uint8_t>(1 | static_cast<unsigned>(s) << 1 |
                                 static_cast<unsigned>(explicit_setting) << 4 |
                                 static_cast<unsigned>(error + 1) << 5);
    }
    /* -Wno-error=x: a warning that is an error by default is a warning */
    if (error < 0 && s == DiagnosticSeverity::Error &&
        d.mapping == DefaultMapping::Error)
        s = DiagnosticSeverity::Warning;
    if (!explicit_setting && (d.kind == DiagnosticClass::Extension ||
                              d.kind == DiagnosticClass::ExtensionWarning)) {
        if (pedantic_errors)
            s = DiagnosticSeverity::Error;
        else if (pedantic && s == DiagnosticSeverity::Ignored)
            s = DiagnosticSeverity::Warning;
    }
    if (s == DiagnosticSeverity::Warning && no_warnings)
        s = DiagnosticSeverity::Ignored;
    /* (clang's DefaultWarnNoWerror: only -Werror=#pragma-messages makes what
       the source tells its reader an error) */
    bool promoted = warnings_as_errors &&
                    !(d.group && !strcmp(d.group, "#pragma-messages"));
    if (s == DiagnosticSeverity::Warning &&
        (error > 0 || (promoted && error == 0)))
        s = DiagnosticSeverity::Error;
    return s;
}

DiagnosticMessage &DiagnosticMessage::operator<<(int64_t value)
{
    if (argument_count < 4) {
        DiagnosticArgument &a = arguments[argument_count++];
        a.is_integer = true;
        a.integer = value;
    }
    return *this;
}

DiagnosticMessage &DiagnosticMessage::text(const char *t, size_t length)
{
    if (argument_count < 4) {
        DiagnosticArgument &a = arguments[argument_count++];
        a.is_integer = false;
        size_t kept = length;
        common::keep_min(kept, sizeof a.text);
        a.length = static_cast<uint8_t>(kept);
        memcpy(a.text, t, a.length);
    }
    return *this;
}

DiagnosticMessage &DiagnosticMessage::operator<<(const char *t)
{
    return text(t, strlen(t));
}

void DiagnosticConsumer::record_mapping_event(MappingEvent::Op op,
                                              const GroupMapping &mapping)
{
    if (mapping_events.empty()) {
        mappings_before_events.clone_from(mappings);
        pushes_before_events.clone_from(mapping_pushes);
    }
    mapping_events.append({.token = UINT32_MAX, .op = op, .mapping = mapping});
}

bool DiagnosticConsumer::map_group(const char *group,
                                   DiagnosticSeverity severity)
{
    if ((!find_group(group, strlen(group)) && strcmp(group, "everything")) ||
        strlen(group) >= 64)
        return false;
    GroupMapping m{};
    memcpy(m.group, group, strlen(group));
    m.severity = severity;
    record_mapping_event(MappingEvent::Op::Map, m);
    mappings.append(m);
    mappings_version++;
    return true;
}

void DiagnosticConsumer::push_mappings()
{
    record_mapping_event(MappingEvent::Op::Push, GroupMapping{});
    mapping_pushes.append(mappings.size());
}

bool DiagnosticConsumer::pop_mappings()
{
    if (mapping_pushes.empty())
        return false;
    record_mapping_event(MappingEvent::Op::Pop, GroupMapping{});
    if (mappings.size() != mapping_pushes.back())
        mappings_version++;
    mappings.resize(mapping_pushes.back());
    mapping_pushes.resize(mapping_pushes.size() - 1);
    return true;
}

DiagnosticMessage &DiagnosticConsumer::issue(DiagnosticId id,
                                             SourceLocation location)
{
    return issue_as(id, location, severity_now(id));
}

DiagnosticSeverity DiagnosticConsumer::severity_now(DiagnosticId id) const
{
    if (severity_found_at[id] == mappings_version)
        return severity_found[id];
    DiagnosticSeverity severity =
        mapped_severity(description(id).nature, options.severity(id), mappings);
    severity_found_at[id] = mappings_version;
    severity_found[id] = severity;
    return severity;
}

void DiagnosticConsumer::stamp_mapping_events(uint32_t token)
{
    for (size_t i = mapping_events.size(); i-- > 0;) {
        if (mapping_events[i].token != UINT32_MAX)
            break;
        mapping_events[i].token = token;
    }
}

DiagnosticSeverity DiagnosticConsumer::severity_at_token(DiagnosticId id,
                                                         uint32_t token) const
{
    if (!mapped_after(token))
        return severity_now(id);
    return severity_at_token(description(id).nature, token);
}

DiagnosticSeverity
DiagnosticConsumer::severity_at_token(const DiagnosticNature &d,
                                      uint32_t token) const
{
    /* OPTIMIZATION: the translation unit is parsed before it is analysed, so
       nearly every token has pragmas after it; between two of them the answer
       is the same */
    const uint32_t events = events_before(token);
    const auto group = std::bit_cast<uintptr_t>(d.group);
    SeverityAt &last =
        severities_at[common::hash_u64(group) % severities_at.size()];
    if (last.events == events && last.nature.group == d.group &&
        last.nature.kind == d.kind && last.nature.mapping == d.mapping)
        return last.severity;
    uint8_t outcome = 0;
    DiagnosticSeverity severity = options.severity(d, outcome);
    if (events == mapping_events.size()) {
        severity = mapped_severity(d, severity, mappings);
    } else {
        OwnedArray<GroupMapping> replayed;
        mappings_at(token, replayed);
        severity = mapped_severity(d, severity, replayed);
    }
    last = {.nature = d, .events = events, .severity = severity};
    return severity;
}

uint32_t DiagnosticConsumer::events_before(uint32_t token) const
{
    uint32_t low = 0, high = mapping_events.size();
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (mapping_events[middle].token > token)
            high = middle;
        else
            low = middle + 1;
    }
    return low;
}

bool DiagnosticConsumer::mapped_after(uint32_t token) const
{
    return !mapping_events.empty() && mapping_events.back().token > token;
}

void DiagnosticConsumer::mappings_at(uint32_t token,
                                     OwnedArray<GroupMapping> &replayed) const
{
    OwnedArray<uint32_t> pushes;
    replayed.clone_from(mappings_before_events);
    pushes.clone_from(pushes_before_events);
    for (const MappingEvent &e : mapping_events) {
        if (e.token > token)
            break;
        if (e.op == MappingEvent::Op::Map) {
            replayed.append(e.mapping);
        } else if (e.op == MappingEvent::Op::Push) {
            pushes.append(replayed.size());
        } else if (!pushes.empty()) {
            replayed.resize(pushes.back());
            pushes.resize(pushes.size() - 1);
        }
    }
}

DiagnosticSeverity DiagnosticConsumer::mapped_severity(
    const DiagnosticNature &d, DiagnosticSeverity severity,
    const OwnedArray<GroupMapping> &in_effect) const
{
    /* the latest #pragma diagnostic that reaches the diagnostic's group */
    if (severity != DiagnosticSeverity::Note)
        for (size_t i = in_effect.size(); i-- > 0;)
            if (group_reaches(in_effect[i].group, strlen(in_effect[i].group),
                              d.group, 0)) {
                severity = in_effect[i].severity;
                /* clang's -w: "all messages which are not Error/Fatal by
                   default (disregarding attempts to upgrade severity ...)",
                   and those mapped to a warning */
                if (options.no_warnings &&
                    (severity == DiagnosticSeverity::Warning ||
                     d.mapping != DefaultMapping::Error))
                    severity = DiagnosticSeverity::Ignored;
                break;
            }
    return severity;
}

void DiagnosticConsumer::discard_since(size_t count)
{
    for (size_t i = count; i < messages.size(); i++) {
        if (messages[i].severity >= DiagnosticSeverity::Error)
            error_count--;
        if (messages[i].severity == DiagnosticSeverity::Fatal)
            fatal_count--;
        else if (messages[i].severity == DiagnosticSeverity::Warning)
            warning_count--;
    }
    messages.resize(count);
}

/* clang issues no warnings in system headers, including one -Werror
 * promoted to an error: the suppression goes by the diagnostic's own
 * class, not by what -Werror turned it into */
bool DiagnosticConsumer::system_header_suppressed(DiagnosticId id,
                                                  SourceLocation location) const
{
    /* #warning is ShowInSystemHeader in clang's DiagnosticLexKinds.td */
    if (id == DiagnosticId::PpHashWarning)
        return false;
    DiagnosticClass dclass = description(id).nature.kind;
    if (dclass != DiagnosticClass::Warning &&
        dclass != DiagnosticClass::Extension &&
        dclass != DiagnosticClass::ExtensionWarning)
        return false;
    if (!files)
        return false;
    return files->in_system_header(location + location_base);
}

DiagnosticMessage &DiagnosticConsumer::issue_as(DiagnosticId id,
                                                SourceLocation location,
                                                DiagnosticSeverity severity)
{
    /* (shown in a system header too: system_header_suppressed) */
    if (id == DiagnosticId::PpHashWarning && files)
        files->prefix_diagnostics_read(location + location_base);
    /* clang: after a fatal error no diagnostic is issued */
    if (suppressed || severity == DiagnosticSeverity::Ignored || fatal_count) {
        discarded = DiagnosticMessage{};
        return discarded;
    }
    DiagnosticMessage m{};
    m.id = id;
    m.severity = severity;
    m.location = location + location_base;
    if (system_header_suppressed(id, location)) {
        discarded = DiagnosticMessage{};
        return discarded;
    }
    if (severity >= DiagnosticSeverity::Error)
        error_count++;
    if (severity == DiagnosticSeverity::Fatal)
        fatal_count++;
    else if (severity == DiagnosticSeverity::Warning)
        warning_count++;
    return messages.append(m);
}

namespace
{

/* the n-th '|'-separated alternative of a %select{...} body */
void append_alternative(const char *body, size_t length, int64_t n,
                        common::Buffer *out)
{
    size_t i = 0, start = 0;
    int depth = 0;
    int64_t k = 0;
    for (; i <= length; i++) {
        if (i < length && body[i] == '{')
            depth++;
        else if (i < length && body[i] == '}')
            depth--;
        else if (i == length || (body[i] == '|' && depth == 0)) {
            if (k++ == n) {
                common::buffer_append(out, body + start, i - start);
                return;
            }
            start = i + 1;
        }
    }
}

void append_argument(const DiagnosticArgument &a, common::Buffer *out)
{
    if (a.is_integer)
        print(out, static_cast<long long>(a.integer));
    else
        common::buffer_append(out, a.text, a.length);
}

} // namespace

/* clang's format language, the part the lexer's messages use: %N, %select,
   %sN (an 's' unless the argument is 1), %plural{1:a|:b}N */
/* the format [f, end) with the arguments substituted; an alternative of a
   %select is itself a format (%1 inside %select{in %1|...}0) */
static void format_into(const DiagnosticMessage &message, const char *f,
                        const char *end, common::Buffer *out)
{
    while (f < end && *f) {
        if (*f != '%') {
            common::buffer_append(out, f++, 1);
            continue;
        }
        f++;
        if (*f == '%') {
            common::buffer_append(out, f++, 1);
            continue;
        }
        const char *name = f;
        while ((*f >= 'a' && *f <= 'z') || (*f >= 'A' && *f <= 'Z'))
            f++;
        auto name_length = static_cast<size_t>(f - name);
        const char *body = "";
        size_t body_length = 0;
        if (*f == '{') {
            int depth = 1;
            body = ++f;
            while (*f && depth) {
                if (*f == '{')
                    depth++;
                else if (*f == '}')
                    depth--;
                f++;
            }
            body_length = static_cast<size_t>(f - body - 1);
        }
        unsigned index = 0;
        while (*f >= '0' && *f <= '9')
            index = index * 10 + static_cast<unsigned>(*f++ - '0');
        if (index >= message.argument_count)
            continue;
        const DiagnosticArgument &a = message.arguments[index];
        if (name_length == 6 && !memcmp(name, "select", 6)) {
            OwnedBuffer alternative;
            append_alternative(body, body_length, a.integer, alternative.get());
            format_into(message, alternative.data(),
                        alternative.data() + alternative.size(), out);
        } else if (name_length == 1 && *name == 's') {
            if (a.integer != 1)
                common::buffer_append(out, "s", 1);
        } else if (name_length == 6 && !memcmp(name, "plural", 6)) {
            /* {1:one|:other} */
            const char *colon =
                static_cast<const char *>(memchr(body, ':', body_length));
            bool one =
                colon && colon == body + 1 && body[0] == '1' && a.integer == 1;
            const char *bar =
                static_cast<const char *>(memchr(body, '|', body_length));
            if (one && bar)
                common::buffer_append(out, colon + 1,
                                      static_cast<size_t>(bar - colon - 1));
            else if (bar)
                common::buffer_append(
                    out, bar + 2,
                    static_cast<size_t>(body + body_length - bar - 2));
        } else
            append_argument(a, out);
    }
}

void diagnostic_text(const DiagnosticMessage &message, common::Buffer *out)
{
    const char *f = description(message.id).format;
    format_into(message, f, f + strlen(f), out);
}

void DiagnosticConsumer::render(const DiagnosticMessage &message,
                                common::Buffer *out) const
{
    static constexpr auto severities =
        enum_table<DiagnosticSeverity, const char *>(
            {"ignored", "note", "remark", "warning", "error", "fatal error"});
    SourcePosition p{};
    if (files)
        p = files->position(message.location);
    else
        p = file->position(message.location);
    print(out, p.file_name, ":", p.line, ":", p.column, ": ",
          severities[message.severity], ": ");
    diagnostic_text(message, out);
    const char *group = diagnostic_group(message.id);
    if (*group)
        print(out, " [-W", group, "]");
    common::buffer_append(out, "\n", 1);
}

} // namespace cplusplus

} // extern "C++"
