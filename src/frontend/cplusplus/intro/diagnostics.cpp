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

#include <string_view>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <bit>
#include <string_view>
#include <utility>
#include "common/hash.h"
#include "diag/warning-policy.h"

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

} // namespace

const char *diagnostic_group(DiagnosticId id)
{
    return description(id).nature.group;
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
    /* (the mapping outlives the pragma's text: its name is the table's) */
    GroupMapping m{.group = diag::warning_group_find(group),
                   .severity = severity};
    if (m.group.row == diag::WarningGroup::no_row) {
        static constexpr std::string_view every_group = "everything";
        if (m.group.name != every_group)
            return false;
        m.group.name = every_group;
    }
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
        mapped_severity(description(id).nature, policy_severity(id), mappings);
    severity_found_at[id] = mappings_version;
    severity_found[id] = severity;
    return severity;
}

DiagnosticSeverity DiagnosticConsumer::policy_severity(DiagnosticId id) const
{
    Optional<DiagnosticSeverity> &kept = policy_severities[id];
    if (!kept)
        kept = diag::policy_severity(policy, description(id).nature);
    return *kept;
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
    DiagnosticSeverity severity = diag::policy_severity(policy, d);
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
    if (severity == DiagnosticSeverity::Note)
        return severity;
    for (size_t i = in_effect.size(); i-- > 0;)
        if (diag::group_reaches(in_effect[i].group, d))
            return diag::pragma_severity(policy, d, in_effect[i].severity);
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
