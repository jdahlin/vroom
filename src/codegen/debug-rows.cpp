/*
 * debug-rows.c: the line table of a function (-g): which source line, column and file each
 * instruction record belongs to.
 *
 * codegen_debug_row_add is called by the lowering at each statement it wants a row for and attaches the current
 * record index to the source location; rows for nothing emitted are dropped.  A pass that deletes or
 * moves records must call codegen_debug_rows_remap so the rows follow (the printers and optimisers do).  File
 * numbers are unit-wide and handed out under E->dmu, so the threads agree on them; the main file is
 * number 0, as in clang (MC maps `.file N` of the main file to 0); below DWARF 5 every number is one more,
 * the main file 1.  Users: arm64's and x86-64's direct emitters, and VIR's lowering driver
 * (codegen/vir/lowering-driver.cpp) at each block and each run of f->loc (x86-64 through x64_dbgrow).
 */
module;

#include <stdint.h>
#include <string.h>
#include <string_view>

#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

static bool is_shown(const common::ShownPath &path, std::string_view as)
{
    return as.size() == path.start.size() + path.rest.size() &&
           as.starts_with(path.start) && as.ends_with(path.rest);
}

/* the .file number of a presumed file name (1-based; under dmu, shared by the threads) */
static uint32_t codegen_debug_file_find(CodegenContext *e, const char *name,
                                        uint32_t len)
{
    CodegenUnit *unit = e->unit;
    uint32_t f = 0;

    const char *mf = unit->options->dbg_name;

    if (e->debug_last_file_name && e->debug_last_file_name_length == len &&
        !memcmp(e->debug_last_file_name, name, len))
        return e->debug_last_file_number;
    const common::ShownPath shown =
        common::path_shown(common::vspan(unit->options->dbg_prefixes,
                                         unit->options->dbg_prefix_count),
                           {name, len});
    if (mf && is_shown(shown, mf))
        return 0; /* the main file is file 0 (as clang; MC maps a .file N of it to 0) */
    port::mutex_lock(&unit->debug_mutex);
    for (uint32_t i = 0; i < unit->debug_files.size() && !f; i++)
        if (is_shown(shown, unit->debug_files[i]))
            f = i + 1;
    if (!f) {
        common::Buffer path = {};
        common::buffer_append(&path, shown.start.data(), shown.start.size());
        common::buffer_append(&path, shown.rest.data(), shown.rest.size());
        unit->debug_files.push_back(strndup(path.p, path.n));
        common::buffer_release(&path);
        f = unit->debug_files.size();
    }
    port::mutex_unlock(&unit->debug_mutex);
    e->debug_last_file_name = name, e->debug_last_file_name_length = len,
    e->debug_last_file_number = f;
    return f;
}

bool codegen_debug_location_get(CodegenContext *e, uint32_t loc, uint32_t *file,
                                uint32_t *line, uint32_t *col)
{
    const char *name = nullptr;
    uint32_t len = 0;

    const cc::Unit *c = e->compile_context;

    if (c->describe_location) {
        if (!c->describe_location(c->describe_location_context, loc, &name,
                                  line, col))
            return false;
        len = static_cast<uint32_t>(strlen(name));
    } else if (!pp::location_describe(c->p, loc, &name, &len, line, col)) {
        return false;
    }
    if (!*line)
        return false;
    *file = codegen_debug_file_find(e, name, len) +
            (dwarf_version(e->compile_context) < 5); /* (DWARF 4: no file 0) */
    return true;
}

void codegen_debug_row_add(CodegenContext *e, uint32_t loc)
{
    uint32_t file = 0, line = 0, col = 0;
    uint32_t inline_call = codegen::debug_location_decode(e, &loc);

    if (!e->is_reachable ||
        !codegen_debug_location_get(e, loc, &file, &line, &col))
        return;
    if (!e->debug_rows.empty() &&
        !e->debug_rows[e->debug_rows.size() - 1].mark &&
        e->debug_rows[e->debug_rows.size() - 1].record_index >= e->record_count)
        e->debug_rows.pop_back(); /* nothing emitted for the previous one */
    e->debug_rows.push_back(VCC_LITERAL(struct CodegenDebugRow, e->record_count,
                                        file, line, col, inline_call, 0));
}

void codegen_debug_rows_remap(CodegenContext *e, uint32_t *j, uint32_t k,
                              uint32_t n)
{
    /* compaction: record k (kept or dropped) is followed by new index n; rows at it move there */
    while (*j < e->debug_rows.size() && e->debug_rows[*j].record_index <= k)
        e->debug_rows[(*j)++].record_index = n;
}

void debug_mark_add(CodegenContext *e, uint32_t record_index, uint32_t id)
{
    e->debug_rows.push_back(CodegenDebugRow{.record_index = record_index,
                                            .file = 0,
                                            .line = 0,
                                            .column = 0,
                                            .inline_call = 0,
                                            .mark = id + 1});
}

bool debug_row_is_printed(const CodegenContext *e, uint32_t r)
{
    if (e->debug_rows[r].mark)
        return false;
    for (uint32_t j = r + 1;
         j < e->debug_rows.size() &&
         e->debug_rows[j].record_index == e->debug_rows[r].record_index;
         j++)
        if (!e->debug_rows[j].mark)
            return false;
    return true;
}

void debug_rows_append(CodegenContext *e, common::Buffer *b, uint32_t function,
                       uint32_t *row, uint32_t k)
{
    for (; *row < e->debug_rows.size() &&
           (k == UINT32_MAX || e->debug_rows[*row].record_index == k);
         ++*row)
        if (e->debug_rows[*row].mark)
            common::buffer_format_append(b, ".Ldbg_v%u_%u:\n", function,
                                         e->debug_rows[*row].mark - 1);
        else if (codegen::debug_row_is_printed(e, *row))
            codegen_debug_row_append(e, b, function, *row);
}

void debug_rows_record_delete(CodegenContext *e, uint32_t k)
{
    /* rows at k keep it (they now start the record that took its place), later rows follow */
    for (uint32_t j = e->debug_rows.size(); j-- > 0;) {
        if (e->debug_rows[j].record_index <= k)
            break;
        e->debug_rows[j].record_index--;
    }
}
} // namespace codegen

} // extern "C++"
