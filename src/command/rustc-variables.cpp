/*
 * rustc-variables.cpp: which variables of the environment a crate's compile can
 * ask for (command/rustc.h).
 *
 * A library is compiled by a later command, in which cargo has set other
 * variables: its record has to say those that env!() and its macros will want.
 * Not the whole environment: that can hold what no file should.
 */
#include <algorithm>
#include <array>

#include "command-reading.h"
#include "command/rustc.h"
#include "text.h"

namespace command::rustc
{

namespace
{

class Search
{
  public:
    Search(vroom::Files &its_files, List<std::string_view> &found)
        : files(its_files), names(found)
    {
    }
    void file_read(std::string_view path);
    void directory_read(std::string_view path, bool is_package);

  private:
    vroom::Files &files;
    List<std::string_view> &names;
    vroom::Storage storage; /* of paths */
};

} // namespace

/* each env!("NAME") and option_env!("NAME"); one whose name is made by another
   macro is not seen */
void Search::file_read(std::string_view path)
{
    static constexpr std::string_view begins = "env!";
    vroom::Status status = vroom::Status::Ok;
    vroom::Diagnostics unused; /* (the compile says what it cannot read) */
    const std::optional<std::string_view> text =
        files.read(path, status, unused);
    if (!text)
        return;
    std::string_view rest = *text;
    for (size_t at = rest.find(begins); at != rest.npos;
         at = rest.find(begins)) {
        rest = text_after(rest, at + begins.size());
        const size_t quote = rest.find_first_not_of(" \t\r\n([{");
        if (quote == rest.npos || rest[quote] != '"')
            continue;
        std::string_view name = text_after(rest, quote + 1);
        name = text_first(name, name.find('"'));
        if (std::ranges::find(names, name) == names.end())
            names.push_back(name);
    }
}

void Search::directory_read(std::string_view path, bool is_package)
{
    static constexpr auto others = std::to_array<std::string_view>(
        {"target", "tests", "benches", "examples"});
    for (const std::string_view name : files.names(path)) {
        if (name.starts_with('.') ||
            (is_package && std::ranges::find(others, name) != others.end()))
            continue;
        const std::string_view whole = storage.text_join({path, "/", name});
        if (name.ends_with(".rs"))
            file_read(whole);
        else if (!name.contains('.'))
            directory_read(whole, false);
    }
}

/* what a crate's macros may ask for as they run; not CARGO_REGISTRY_TOKEN */
static bool is_cargos(std::string_view name)
{
    return name.starts_with("CARGO_PKG_") ||
           name.starts_with("CARGO_MANIFEST_") || name == "CARGO_CRATE_NAME" ||
           name == "CARGO_BIN_NAME" || name == "CARGO_PRIMARY_PACKAGE" ||
           name == "OUT_DIR";
}

void variables_find(Command &command,
                    common::VspanRange<const EnvironmentVariable> environment,
                    common::VspanRange<const std::string_view> read,
                    vroom::Files &files)
{
    vroom::Storage &storage = command.parsed.invocation()->storage;
    List<std::string_view> names;
    Search search(files, names);
    for (const std::string_view path : read)
        if (path.ends_with(".rs"))
            search.file_read(path);
    if (read.empty()) {
        std::string_view directory = command.crate.source;
        const size_t slash = directory.find_last_of("/\\");
        directory = text_first(directory, slash);
        if (slash == directory.npos)
            directory = ".";
        search.directory_read(directory, files.exists(storage.text_join(
                                             {directory, "/Cargo.toml"})));
    }
    List<CrateVariable> variables;
    for (const EnvironmentVariable &variable : environment)
        if (is_cargos(variable.name) ||
            std::ranges::find(names, variable.name) != names.end())
            variables.push_back({.name = storage.text_copy(variable.name),
                                 .value = storage.text_copy(variable.value)});
    command.crate.variables = storage.array_copy<CrateVariable>(variables);
}

} // namespace command::rustc
