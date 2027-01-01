/*
 * crate-record.cpp: a crate as a file (command/crate-record.h).
 *
 *   vrustc-crate-1\n  then fields, each: its kind, a byte; its text; a zero byte
 *
 * A pair's two halves are apart at the first "=", which no name has.
 */
#include "command/crate-record.h"

#include "command-reading.h"
#include "common/archive-reader.h"
#include "text.h"

namespace command
{

static constexpr std::string_view beginning = "vrustc-crate-1\n";

enum class Field : char {
    Name = 'n',
    Id = 'i',
    Source = 's',
    Directory = 'd',
    Edition = 'e', /* RustEdition's number */
    DebugAssertions = 'a',
    OverflowChecks = 'o',
    Condition = 'c',
    RemappedPrefix = 'p',
    RemappedScope = 'r',
    Variable = 'v',
    Use = 'u',
    LinkWord = 'l',
    End = '.' /* the file is whole */
};

static void field_write(common::Buffer &text, Field kind,
                        std::string_view first, std::string_view second = {})
{
    const auto letter = static_cast<char>(kind);
    common::buffer_append(&text, &letter, 1);
    common::buffer_append(&text, first.data(), first.size());
    if (kind == Field::Variable || kind == Field::Use) {
        common::buffer_append(&text, "=", 1);
        common::buffer_append(&text, second.data(), second.size());
    }
    common::buffer_append(&text, "", 1);
}

void crate_record_write(const Crate &crate, common::Buffer &text)
{
    common::buffer_append(&text, beginning.data(), beginning.size());
    field_write(text, Field::Name, crate.name);
    field_write(text, Field::Id, crate.id);
    field_write(text, Field::Source, crate.source);
    field_write(text, Field::Directory, crate.directory);
    const char edition =
        static_cast<char>('0' + static_cast<int>(crate.edition));
    field_write(text, Field::Edition, {&edition, 1});
    if (crate.debug_assertions)
        field_write(text, Field::DebugAssertions, {});
    if (crate.overflow_checks)
        field_write(text, Field::OverflowChecks, {});
    for (const std::string_view condition : crate.conditions)
        field_write(text, Field::Condition, condition);
    for (const vroom::RustRemap &remap : crate.remaps) {
        Field kind = Field::RemappedPrefix;
        if (remap.kind == vroom::RustRemapKind::Scope)
            kind = Field::RemappedScope;
        field_write(text, kind, remap.value);
    }
    for (const CrateVariable &variable : crate.variables)
        field_write(text, Field::Variable, variable.name, variable.value);
    for (const CrateUse &use : crate.uses)
        field_write(text, Field::Use, use.name, use.path);
    for (const std::string_view word : crate.link_words)
        field_write(text, Field::LinkWord, word);
    field_write(text, Field::End, {});
}

/* the member of an archive that is a record; empty: there is none */
static std::string_view record_member(std::string_view file)
{
    common::ArchiveCursor cursor{};
    common::archive_cursor_init(&cursor, file.data(), file.size());
    common::ArchiveMember member{};
    while (common::archive_member_next(&cursor, &member)) {
        if (!member.header_valid || !member.data_fits)
            return {};
        const std::string_view text(
            static_cast<const char *>(static_cast<const void *>(member.data)),
            member.size);
        if (member.kind == common::ArchiveMemberKind::File &&
            text.starts_with(beginning))
            return text;
        common::archive_cursor_advance(&cursor, &member);
    }
    return {};
}

bool crate_record_read(std::string_view file, vroom::Storage &storage,
                       Crate &crate)
{
    std::string_view text = file;
    if (common::archive_format_detect(file.data(), file.size()) ==
        common::ArchiveFormat::Regular)
        text = record_member(file);
    if (!text.starts_with(beginning))
        return false;
    /* (the file may go before the crate does) */
    std::string_view rest =
        storage.text_copy(text_after(text, beginning.size()));
    List<std::string_view> conditions, link_words;
    List<vroom::RustRemap> remaps;
    List<CrateVariable> variables;
    List<CrateUse> uses;
    bool is_whole = false;
    while (!rest.empty() && !is_whole) {
        const auto kind = static_cast<Field>(rest.front());
        std::string_view value = text_after(text_cut(rest, '\0'), 1);
        switch (kind) {
        case Field::Name:
            crate.name = value;
            break;
        case Field::Id:
            crate.id = value;
            break;
        case Field::Source:
            crate.source = value;
            break;
        case Field::Directory:
            crate.directory = value;
            break;
        case Field::Edition: {
            uint8_t number = 0;
            if (!number_parse(value, number) ||
                number > static_cast<uint8_t>(vroom::RustEdition::Rust2024))
                return false;
            crate.edition = static_cast<vroom::RustEdition>(number);
            break;
        }
        case Field::DebugAssertions:
            crate.debug_assertions = true;
            break;
        case Field::OverflowChecks:
            crate.overflow_checks = true;
            break;
        case Field::Condition:
            conditions.push_back(value);
            break;
        case Field::RemappedPrefix:
            remaps.push_back({.value = value});
            break;
        case Field::RemappedScope:
            remaps.push_back(
                {.kind = vroom::RustRemapKind::Scope, .value = value});
            break;
        case Field::Variable: {
            const std::string_view name = text_cut(value, '=');
            variables.push_back({.name = name, .value = value});
            break;
        }
        case Field::Use: {
            const std::string_view name = text_cut(value, '=');
            uses.push_back({.name = name, .path = value});
            break;
        }
        case Field::LinkWord:
            link_words.push_back(value);
            break;
        case Field::End:
            is_whole = true;
            break;
        }
    }
    crate.conditions = storage.array_copy<std::string_view>(conditions);
    crate.remaps = storage.array_copy<vroom::RustRemap>(remaps);
    crate.variables = storage.array_copy<CrateVariable>(variables);
    crate.uses = storage.array_copy<CrateUse>(uses);
    crate.link_words = storage.array_copy<std::string_view>(link_words);
    return is_whole && !crate.id.empty() && !crate.source.empty();
}

} // namespace command
