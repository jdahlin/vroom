/*
 * vtest --check cxx-record-writers: sema2's owned records are written by their owner alone
 * (doc/STYLE-sema.md).  Which directory of sema2 may include which is vtest --check layering's.
 */
#include <array>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 3> suffixes = {".cpp", ".h", ".inc"};
constexpr const char *sema2_root = "src/frontend/cplusplus/sema2/";

/* sema2's records with one writer (doc/STYLE-sema.md, "Give each decision an
   owner"): the text that writes the field appears in the owner alone (a
   file, or every file under a directory ending in '/') */
struct Sema2Writer {
    const char *writes;
    const char *owner;
    const char *why;
};
constexpr std::array<Sema2Writer, 19> sema2_writers = {{
    {.writes = "cc::RawRelocation",
     .owner = "lower/back-end.",
     .why = "lowering stores addresses in ObjectData; the C unit's record is "
            "the back end's"},
    {.writes = "mutable_record(context)",
     .owner = "context/",
     .why = "an entity's record is changed by its mutations, in context/"},
    {.writes = "get_record(",
     .owner = "context/",
     .why = "the context's record accessors are its own and its entities'"},
    {.writes = "get_declaration(",
     .owner = "context/",
     .why = "the context's record accessors are its own and its entities'"},
    {.writes = ".instantiation = ",
     .owner = "context/specializations.cpp",
     .why = "a specialization's state changes through Specializations"},
    {.writes = ".explicitly = ",
     .owner = "context/specializations.cpp",
     .why = "explicit specialization and instantiation are Specializations'"},
    {.writes = ".specialization_keys",
     .owner = "storage/specialization-keys.cpp",
     .why = "the specialization index is SpecializationKeys'"},
    {.writes = "record.concept_ = ",
     .owner = "context/template.cpp",
     .why = "a template's records change through Template's mutations"},
    {.writes = "record.instantiation_pattern = ",
     .owner = "context/class.cpp",
     .why = "a class's records change through Class's mutations"},
    {.writes = "record.data_size = ",
     .owner = "context/class.cpp",
     .why = "a class's layout is recorded through Class::record_layout"},
    {.writes = "record.pod_for_layout = ",
     .owner = "context/class.cpp",
     .why = "a class's layout is recorded through Class::record_layout"},
    {.writes = "record.holds_empty = ",
     .owner = "context/class.cpp",
     .why = "a class's layout is recorded through Class::record_layout"},
    {.writes = ".flexible_array = ",
     .owner = "context/class.cpp",
     .why = "a class's records change through Class's mutations"},
    {.writes = "record.bit_shift = ",
     .owner = "context/class.cpp",
     .why = "a member's place is recorded through DataMember::place_bit_field"},
    {.writes = ".vtable_slot = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".defaulted = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".deleted = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".static_member = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
    {.writes = ".constructor = ",
     .owner = "context/function.cpp",
     .why = "a function's records change through Function's mutations"},
}};

bool source_suffix(const char *path)
{
    bool found = false;
    for (const char *s : suffixes)
        found = found || ends_with(path, s);
    return found;
}

int run_record_writers(Context &c)
{
    int files = 0;
    int written = 0;
    size_t root = strlen(sema2_root);
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (!source_suffix(f.path) || strncmp(f.path, sema2_root, root))
            continue;
        files++;
        for (const Sema2Writer &rule : sema2_writers) {
            if (!strncmp(f.path + root, rule.owner, strlen(rule.owner)))
                continue;
            const char *at = strstr(f.text, rule.writes);
            if (!at)
                continue;
            int line = 1;
            for (const char *p = f.text; p < at; p++)
                line += static_cast<int>(*p == '\n');
            c.print("%s:%d: writes `%s` outside %s: %s (doc/STYLE-sema.md)",
                    f.path, line, rule.writes, rule.owner, rule.why);
            written++;
        }
    }
    c.print("cxx-record-writers: %d files of sema2, %d record(s) written past "
            "their owner",
            files, written);
    return verdict(written != 0);
}

Check record_writers = {
    .name = "cxx-record-writers",
    .about = "sema2's owned records are written by their owner alone",
    .run = run_record_writers};
CheckRegistration record_writers_registration(&record_writers);

} // namespace

} // namespace vtest_check
