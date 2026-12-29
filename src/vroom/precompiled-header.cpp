/*
 * precompiled-header.cpp: the file of a precompiled header
 * (precompiled-header.h).
 *
 * After the first line it is entries: a word, a size, and as many bytes.
 *   need     NAME=VALUE: what the user's command has to have too
 *   define, undefine, include, macros
 *            the actions before a header, in order
 *   header   its path; it ends the layer
 *   input    a file's path
 *   state    the InputState of the input before it
 *   end
 */
#include "precompiled-header.h"

#include <array>
#include <limits.h>
#include <optional>
#include <stdio.h>
#include <string.h>

#include "common/digest.h"
#include "path.h"
#include "port/fd.h"

namespace vroom
{

template <class T> using List = common::Owned<common::vector<T>>;

static constexpr std::string_view first_line = "VROOMPCH 1\n";

struct InputState {
    int64_t size = 0, time = 0;
    uint64_t digest = 0;
};

static const char *whole_path(std::string_view directory, std::string_view path,
                              Storage &storage)
{
    if (directory.empty() || path_is_whole(path))
        return storage.text_copy(path).data();
    return storage.text_join({directory, "/", path}).data();
}

/* without links, so that it means the same in every directory */
static std::string_view real_path(std::string_view directory,
                                  std::string_view path, Storage &storage)
{
    const char *whole = whole_path(directory, path, storage);
    std::array<char, PATH_MAX> real{};
    return port::path_real(whole, real.data()) ? storage.text_copy(real.data())
                                               : std::string_view(whole);
}

/* ---- what has to be the same ---- */

struct Need {
    std::string_view name, value;
};

static std::string_view number(int64_t value, Storage &storage)
{
    std::array<char, 24> digits{};
    snprintf(digits.data(), digits.size(), "%lld",
             static_cast<long long>(value));
    return storage.text_copy(digits.data());
}

/* (clang's names of them, where it has one) */
static std::array<Need, 5> needs_of(const CompileJob &job, Storage &storage)
{
    int64_t standard = 0;
    if (const auto *c = std::get_if<COptions>(&job.source.language))
        standard = static_cast<int64_t>(c->standard);
    else if (const auto *cxx = std::get_if<CxxOptions>(&job.source.language))
        standard = static_cast<int64_t>(cxx->standard);
    const FloatOptions &floating = job.codegen.settings.floating;
    return {
        {{.name = "language",
          .value = number(static_cast<int64_t>(job.source.language.index()),
                          storage)},
         {.name = "language standard", .value = number(standard, storage)},
         {.name = "OptimizationLevel",
          .value = number(static_cast<int64_t>(job.codegen.settings.level),
                          storage)},
         {.name = "relocation model",
          .value =
              number(static_cast<int64_t>(job.codegen.relocation), storage)},
         {.name = "fast math",
          .value = number(!floating.nans && !floating.infinities, storage)}}};
}

/* ---- macros ---- */

/* the macro that a Define or an Undefine names, and what follows its name */
struct MacroText {
    std::string_view name, value;
};
static MacroText macro_of(const MacroAction &action)
{
    const size_t end = action.text.find_first_of("=(");
    if (end == action.text.npos)
        return {.name = action.text,
                .value = action.kind == MacroActionKind::Define
                             ? std::string_view("=1")
                             : std::string_view()};
    std::string_view value = action.text;
    value.remove_prefix(end);
    return {.name = {action.text.data(), end}, .value = value};
}

static bool names_macro(const MacroAction &action)
{
    return action.kind == MacroActionKind::Define ||
           action.kind == MacroActionKind::Undefine;
}

/* the last of `actions` that names the macro; null: none does */
static const MacroAction *last_of(common::VspanRange<const MacroAction> actions,
                                  std::string_view name)
{
    const MacroAction *last = nullptr;
    for (const MacroAction &action : actions)
        if (names_macro(action) && macro_of(action).name == name)
            last = &action;
    return last;
}

static const MacroAction *last_of(const HeaderLayers &layers,
                                  std::string_view name)
{
    const MacroAction *last = nullptr;
    for (const HeaderLayer &layer : layers)
        if (const MacroAction *found = last_of(layer.actions, name))
            last = found;
    return last;
}

static bool is_same(const MacroAction &a, const MacroAction &b)
{
    return a.kind == b.kind && macro_of(a).value == macro_of(b).value;
}

common::VspanRange<const MacroAction>
actions_after(const HeaderLayers &layers,
              common::VspanRange<const MacroAction> actions, Storage &storage)
{
    if (layers.empty())
        return actions;
    List<MacroAction> left;
    for (const MacroAction &action : actions) {
        if (names_macro(action)) {
            const std::string_view name = macro_of(action).name;
            const MacroAction *before = last_of(layers, name);
            if (last_of(actions, name) != &action ||
                (before && is_same(*before, action)))
                continue;
        }
        left.push_back(action);
    }
    return storage.array_copy<MacroAction>(left);
}

/* ---- writing ---- */

using Bytes = List<uint8_t>;

static void add(Bytes &bytes, const void *from, size_t size)
{
    const auto *first = static_cast<const uint8_t *>(from);
    bytes.append_range(common::VspanRange<const uint8_t>(first, first + size));
}

static void entry_add(Bytes &bytes, std::string_view word,
                      std::string_view value)
{
    std::array<char, 24> size{};
    const int digits =
        snprintf(size.data(), size.size(), " %zu\n", value.size());
    add(bytes, word.data(), word.size());
    add(bytes, size.data(), static_cast<size_t>(digits));
    add(bytes, value.data(), value.size());
    add(bytes, "\n", 1);
}

struct ActionWord {
    MacroActionKind kind;
    std::string_view word;
};
static constexpr auto action_words = std::to_array<ActionWord>(
    {{.kind = MacroActionKind::Define, .word = "define"},
     {.kind = MacroActionKind::Undefine, .word = "undefine"},
     {.kind = MacroActionKind::Include, .word = "include"},
     {.kind = MacroActionKind::IncludeMacros, .word = "macros"}});

static void layer_add(Bytes &bytes, const HeaderLayer &layer)
{
    for (const MacroAction &action : layer.actions)
        for (const ActionWord &known : action_words)
            if (known.kind == action.kind)
                entry_add(bytes, known.word, action.text);
    entry_add(bytes, "header", layer.header);
}

void precompiled_header_write(const CompileJob &job, const HeaderLayers &layers,
                              common::VspanRange<const FileRead> read,
                              Storage &storage, Bytes &bytes)
{
    const std::string_view directory = job.place.directory;
    add(bytes, first_line.data(), first_line.size());
    for (const Need &need : needs_of(job, storage))
        entry_add(bytes, "need",
                  storage.text_join({need.name, "=", need.value}));
    for (const HeaderLayer &layer : layers)
        layer_add(bytes, layer);
    layer_add(
        bytes,
        {.actions = actions_after(layers, job.preprocessor.actions, storage),
         .header = real_path(directory, job.source.path, storage)});
    for (const FileRead &file : read) {
        const std::string_view path = real_path(directory, file.path, storage);
        port::FileStat information{};
        if (port::path_stat(path.data(), &information))
            continue; /* (a given one) */
        const InputState state = {.size = information.st_size,
                                  .time = information.st_mtim.tv_sec,
                                  .digest = file.digest};
        const void *state_bytes = &state;
        entry_add(bytes, "input", path);
        entry_add(bytes, "state",
                  {static_cast<const char *>(state_bytes), sizeof(state)});
    }
    entry_add(bytes, "end", {});
}

/* ---- reading ---- */

struct Entry {
    std::string_view word, value;
};

/* the next entry, taken off `text`; empty: there is no whole one */
static std::optional<Entry> entry_take(std::string_view &text)
{
    const size_t space = text.find(' ');
    if (space == text.npos)
        return std::nullopt;
    Entry entry = {.word = {text.data(), space}, .value = {}};
    text.remove_prefix(space + 1);
    size_t size = 0;
    while (!text.empty() && text.front() >= '0' && text.front() <= '9' &&
           size < text.size()) {
        size = size * 10 + static_cast<size_t>(text.front() - '0');
        text.remove_prefix(1);
    }
    /* (its two new-lines are there too) */
    if (text.size() < 2 || size > text.size() - 2 || text.front() != '\n' ||
        text[size + 1] != '\n')
        return std::nullopt;
    entry.value = {text.data() + 1, size};
    text.remove_prefix(size + 2);
    return entry;
}

namespace
{
struct Reading {
    const CompileJob &job;
    std::string_view path; /* the file's, for messages */
    Storage &storage;
    Diagnostics &diagnostics;

    Status refuse(std::string_view id,
                  std::initializer_list<std::string_view> message,
                  Severity severity = Severity::Error)
    {
        diagnostics.add({.severity = severity,
                         .id = id,
                         .message = storage.text_join(message)});
        return Status::Failed;
    }
    Status none()
    {
        return refuse("err_fe_not_a_pch_file",
                      {"input is not a PCH file: '", path, "'"});
    }
};
} // namespace

static Status need_check(Reading &reading, const std::array<Need, 5> &has,
                         std::string_view text)
{
    for (const Need &need : has) {
        const std::string_view whole =
            reading.storage.text_join({need.name, "=", need.value});
        if (whole == text)
            return Status::Ok;
        if (text.starts_with(need.name) && text.size() > need.name.size() &&
            text[need.name.size()] == '=')
            return reading.refuse("err_pch_langopt_value_mismatch",
                                  {need.name, " differs in precompiled file '",
                                   reading.path, "' vs. current file"});
    }
    return reading.none();
}

static Status input_check(Reading &reading, std::string_view path,
                          const InputState &before)
{
    const PrecompiledHeader &asked = reading.job.preprocessor.precompiled;
    port::FileStat now{};
    const char *whole = reading.storage.text_copy(path).data();
    if (!port::path_stat(whole, &now) && now.st_size == before.size) {
        if (!asked.validated || now.st_mtim.tv_sec == before.time)
            return Status::Ok;
        if (asked.contents_compared) {
            Files files({});
            Status status = Status::Ok;
            const auto text = files.read(path, status, reading.diagnostics);
            if (text && common::digest_xxh3(text->data(), text->size()) ==
                            before.digest)
                return Status::Ok;
        }
    }
    return reading.refuse("err_fe_pch_file_modified",
                          {"file '", path,
                           "' has been modified since the precompiled header '",
                           reading.path, "' was built"},
                          Severity::Fatal);
}

/* a macro that the layers and the job's command define differently */
static Status macros_check(Reading &reading, const HeaderLayers &layers)
{
    for (const MacroAction &own : reading.job.preprocessor.actions) {
        if (!names_macro(own))
            continue;
        const MacroText macro = macro_of(own);
        const MacroAction *before = last_of(layers, macro.name);
        if (!before ||
            last_of(reading.job.preprocessor.actions, macro.name) != &own ||
            is_same(*before, own))
            continue;
        std::array<std::string_view, 2> values = {macro_of(*before).value,
                                                  macro.value};
        for (size_t i = 0; i < values.size(); i++) {
            if ((i ? &own : before)->kind == MacroActionKind::Undefine)
                values[i] = "(undefined)";
            else if (values[i].starts_with('='))
                values[i].remove_prefix(1);
        }
        return reading.refuse("err_pch_macro_def_conflict",
                              {"definition of macro '", macro.name,
                               "' differs between the precompiled file '",
                               reading.path, "' ('", values[0],
                               "') and the command line ('", values[1], "')"});
    }
    return Status::Ok;
}

static Status entries_read(Reading &reading, std::string_view text,
                           HeaderLayers &layers)
{
    const std::array<Need, 5> has = needs_of(reading.job, reading.storage);
    List<MacroAction> actions;
    std::string_view input;
    while (const std::optional<Entry> entry = entry_take(text)) {
        const std::string_view value = entry->value;
        Status status = Status::Ok;
        const ActionWord *action = nullptr;
        for (const ActionWord &known : action_words)
            if (known.word == entry->word)
                action = &known;
        if (action) {
            actions.push_back({.kind = action->kind,
                               .text = reading.storage.text_copy(value)});
        } else if (entry->word == "need") {
            status = need_check(reading, has, value);
        } else if (entry->word == "header") {
            layers.push_back(
                {.actions = reading.storage.array_copy<MacroAction>(actions),
                 .header = reading.storage.text_copy(value)});
            actions.clear();
        } else if (entry->word == "input") {
            input = value;
        } else if (entry->word == "state" &&
                   value.size() == sizeof(InputState)) {
            InputState state;
            void *to = &state;
            memcpy(to, value.data(), sizeof(state));
            status = input_check(reading, input, state);
        } else if (entry->word == "end" && !layers.empty() && text.empty()) {
            return macros_check(reading, layers);
        } else {
            status = reading.none();
        }
        if (status != Status::Ok)
            return status;
    }
    return reading.none(); /* cut off */
}

Status precompiled_header_read(const CompileJob &job, Files &files,
                               Storage &storage, HeaderLayers &layers,
                               Diagnostics &diagnostics)
{
    const std::string_view path = job.preprocessor.precompiled.path;
    Reading reading = {.job = job,
                       .path = real_path(job.place.directory, path, storage),
                       .storage = storage,
                       .diagnostics = diagnostics};
    Status status = Status::Ok;
    std::optional<std::string_view> text =
        files.read(path, status, diagnostics);
    if (status != Status::Ok)
        return status;
    if (!text)
        return reading.refuse("err_fe_pch_file_not_found",
                              {"PCH file '", reading.path, "' not found"},
                              Severity::Fatal);
    if (!text->starts_with(first_line))
        return reading.none();
    text->remove_prefix(first_line.size());
    return entries_read(reading, *text, layers);
}

} // namespace vroom
