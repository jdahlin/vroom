/*
 * include-directive.cpp: [cpp.include] Source file inclusion.
 *
 * [cpp.include]/1: "A #include directive shall identify a header or source
 * file that can be processed by the implementation."  The places searched
 * ([cpp.include]/2: "a sequence of implementation-defined places") are
 * [impl.clang] clang's: for "q-char-sequence" the directory of the including file, then
 * -iquote's; for both forms then -I's, -isystem's and -idirafter's, each in
 * command line order.  A file is named as clang names it: the directory, a
 * slash and the q-char-sequence or h-char-sequence.
 */
#include <stdio.h>

#include "port/fd.h"
#include "port/path.h"
#include <algorithm>
#include "../cplusplus-internal.h"

namespace cplusplus
{

namespace
{

/* the place of a directory in the search: -iquote first, then -I,
   -isystem, -idirafter, each in command line order */
unsigned search_rank(IncludeSearch s)
{
    return static_cast<unsigned>(s);
}

} // namespace

namespace
{

const char *stat_memo_name(const void *entries, uint32_t index,
                           uint32_t *length)
{
    const auto &memo = *static_cast<const StatMemo *>(entries);
    const StatMemoEntry &e = memo.entries[index];
    *length = e.length;
    return memo.text.data() + e.offset;
}

} // namespace

int Preprocessor::stat_file(const char *path, port::FileStat *st) const
{
    OwnedBuffer storage;
    const char *real = files.on_disk(path, storage);
    if (options.probe)
        options.probe.value()(real);
    auto length = static_cast<uint32_t>(strlen(path));
    uint32_t known = common::string_index_find(&stat_memo.index, &stat_memo,
                                               stat_memo_name, path, length);
    if (known != VSTRING_INDEX_NONE) {
        const StatMemoEntry &e = stat_memo.entries[known];
        if (e.result == 0)
            *st = e.stat;
        return e.result;
    }
    StatMemoEntry e{};
    e.offset = static_cast<uint32_t>(stat_memo.text.size());
    e.length = length;
    e.result = port::path_stat(real, st);
    if (e.result == 0)
        e.stat = *st;
    common::buffer_append(stat_memo.text.get(), path, length);
    stat_memo.entries.append(e);
    common::string_index_add(&stat_memo.index, &stat_memo, stat_memo_name,
                             stat_memo.entries.size() - 1);
    return e.result;
}

void Preprocessor::note_dependency(const char *path, bool system)
{
    if (options.dependency)
        options.dependency.value()(path, system);
}

/*
 * [cpp.include]/2-3: the file named by a header-name's characters between
 * the delimiters, searched for from the directory after after_directory
 * (clang's #include_next), its path in `path`.  [cpp.include]/3: "If this
 * search is not supported, or if the search fails, the directive is
 * reprocessed as if it read # include < h-char-sequence > new-line".
 */
bool Preprocessor::find_header(const char *name, size_t length, bool angled,
                               int32_t after_directory, OwnedBuffer &path,
                               int32_t *directory, bool *system)
{
    port::FileStat st;
    *directory = -1;
    *system = false;
    path.clear();
    if (length && port::path_is_absolute(name)) {
        common::buffer_append(path.get(), name, length);
        common::buffer_append(path.get(), "", 1);
        return stat_file(path.data(), &st) == 0 &&
               port::mode_is_regular(st.st_mode);
    }
    if (!angled && after_directory < 0 && !inclusions.empty()) {
        /* the directory of the file containing the directive */
        const char *includer = inclusions.back().file->name.c_str();
        const char *slash = strrchr(includer, '/');
        if (slash)
            common::buffer_append(path.get(), includer,
                                  static_cast<size_t>(slash - includer));
        else
            common::buffer_append(path.get(), ".", 1);
        common::buffer_append(path.get(), "/", 1);
        common::buffer_append(path.get(), name, length);
        common::buffer_append(path.get(), "", 1);
        if (stat_file(path.data(), &st) == 0 &&
            port::mode_is_regular(st.st_mode)) {
            *system = inclusions.back().system_header;
            return true;
        }
    }
    const auto &dirs = options.include_directories;
    int32_t position = 0;
    for (unsigned rank = 0; rank < 4; rank++)
        for (auto dir : dirs) {
            if (search_rank(dir.search) != rank)
                continue;
            int32_t here = position++;
            if (here <= after_directory)
                continue;
            if (angled && dir.search == IncludeSearch::Quote)
                continue;
            path.clear();
            size_t n = strlen(dir.path);
            common::buffer_append(path.get(), dir.path, n);
            if (n && dir.path[n - 1] != '/')
                common::buffer_append(path.get(), "/", 1);
            common::buffer_append(path.get(), name, length);
            common::buffer_append(path.get(), "", 1);
            if (stat_file(path.data(), &st) == 0 &&
                port::mode_is_regular(st.st_mode)) {
                *directory = here;
                *system = dir.search == IncludeSearch::System ||
                          dir.search == IncludeSearch::After;
                return true;
            }
        }
    return false;
}

/*
 * The header-name of [cpp.include]/4's form: "The preprocessing tokens
 * after include in the directive are processed just as in normal text ...
 * The method by which a sequence of preprocessing tokens between a < and a
 * > preprocessing token pair or a pair of " characters is combined into a
 * single header name preprocessing token is implementation-defined": as
 * [impl.clang] clang, their spellings, a space where white space preceded a token.
 * Footnote 1: "adjacent string-literals are not concatenated".
 */
bool Preprocessor::header_name_from_tokens(const PreprocessingToken &first,
                                           OwnedBuffer &header,
                                           SourceLocation *at)
{
    OwnedArray<PreprocessingToken> line;
    line.append(first);
    for (PreprocessingToken t = directive_token(); !is_end(t);
         t = directive_token())
        line.append(t);
    size_t depth = contexts.size();
    push_tokens(line.data(), line.size(), -1, true);
    OwnedArray<PreprocessingToken> expanded;
    for (PreprocessingToken t; read_expanded(t);)
        expanded.append(t);
    while (contexts.size() > depth)
        pop_context();
    header.clear();
    if (expanded.empty()) {
        diagnostics.issue(DiagnosticId::ErrPpExpectsFilename, directive_end);
        return false;
    }
    *at = expanded[0].location;
    size_t used = 1;
    if (expanded[0].kind == PreprocessingTokenKind::StringLiteral &&
        expanded[0].prefix == EncodingPrefix::None && !expanded[0].raw)
        files.spelling(expanded[0], header.get());
    else if (is_operator(expanded[0], PreprocessingOpOrPunc::Less)) {
        common::buffer_append(header.get(), "<", 1);
        for (;; used++) {
            if (used == expanded.size()) {
                diagnostics.issue(DiagnosticId::ErrPpExpectsFilename,
                                  expanded[0].location);
                return false;
            }
            const PreprocessingToken &t = expanded[used];
            if (is_operator(t, PreprocessingOpOrPunc::Greater)) {
                common::buffer_append(header.get(), ">", 1);
                used++;
                break;
            }
            if (t.after_white_space && used > 1)
                common::buffer_append(header.get(), " ", 1);
            files.spelling(t, header.get());
        }
    } else {
        diagnostics.issue(DiagnosticId::ErrPpExpectsFilename,
                          expanded[0].location);
        return false;
    }
    if (used < expanded.size())
        diagnostics.issue(DiagnosticId::ExtPpExtraTokensAtEol,
                          expanded[used].location)
            << "include";
    return true;
}

/*
 * [cpp.include]/2: "# include < h-char-sequence > new-line ... causes the
 * replacement of that directive by the entire contents of the header";
 * /3 the same for "q-char-sequence"; /4 the form with pp-tokens.  The
 * extensions [ext:gnu_include_next] (include-next.cpp) and
 * [ext:clang_import_directive] go through here too:
 *
 *     control-line:
 *         # import pp-tokens new-line
 */
void Preprocessor::directive_include(const PreprocessingToken &name,
                                     DirectiveKind kind)
{
    OwnedBuffer directive;
    files.spelling(name, directive.get());
    char directive_text[16];
    snprintf(directive_text, sizeof directive_text, "%.*s",
             static_cast<int>(directive.size()), directive.data());
    /* [ext:gnu_include_next], [ext:clang_import_directive] */
    if (kind == DirectiveKind::IncludeNext)
        diagnostics.issue(DiagnosticId::ExtPpIncludeNextDirective,
                          name.location);
    if (kind == DirectiveKind::Import)
        diagnostics.issue(DiagnosticId::ExtPpImportDirective, name.location);

    PreprocessingToken t = directive_token(true);
    OwnedBuffer header;
    SourceLocation at = t.location;
    if (is_end(t)) {
        diagnostics.issue(DiagnosticId::ErrPpExpectsFilename, t.location);
        return;
    }
    if (t.kind == PreprocessingTokenKind::HeaderName) {
        files.spelling(t, header.get());
        expect_end_of_directive(directive_text);
    } else if (!header_name_from_tokens(t, header, &at))
        return;
    if (header.size() <= 2) {
        diagnostics.issue(DiagnosticId::ErrPpEmptyFilename, at);
        return;
    }
    bool angled = header.data()[0] == '<';
    int32_t after = -1;
    if (kind == DirectiveKind::IncludeNext) /* [ext.gnu] */
        after = include_next_start(name);

    OwnedBuffer path;
    int32_t directory = 0;
    bool system = false;
    if (!find_header(header.data() + 1, header.size() - 2, angled, after, path,
                     &directory, &system)) {
        diagnostics.issue(DiagnosticId::ErrPpFileNotFound, at)
            .text(header.data() + 1, header.size() - 2);
        return;
    }
    /* [cpp.include]/6: "up to an implementation-defined nesting limit" */
    if (include_limit_reached)
        return;
    if (inclusions.size() > options.include_nesting_limit) {
        /* [impl.clang] once, and no file is included after it (an
           inclusion cycle ends) */
        diagnostics.issue(DiagnosticId::ErrPpIncludeTooDeep, at);
        include_limit_reached = true;
        return;
    }
    port::FileStat st;
    /* OPTIMIZATION: the guard only for a file stat identifies */
    bool identified = stat_file(path.data(), &st) == 0;
    /* before a skip below: a file included again is still depended on */
    note_dependency(path.data(), system);
    if (identified)
        note_include(static_cast<uint64_t>(st.st_dev),
                     static_cast<uint64_t>(st.st_ino));
    for (const IncludedOnce &o : once_files)
        if (o.device == st.st_dev && o.inode == st.st_ino)
            return;
    /* [ext.clang] #import: not a file entered before, the main file too */
    if (kind == DirectiveKind::Import)
        for (const IncludedOnce &o : entered_files)
            if (o.device == st.st_dev && o.inode == st.st_ino)
                return;
    entered_files.append({.device = st.st_dev, .inode = st.st_ino});
    /* OPTIMIZATION: the multiple-include guard; a file it skips was opened
       before, so an #import of it is recorded as if entered */
    if (identified && guard_skips(st.st_dev, st.st_ino)) {
        if (kind == DirectiveKind::Import)
            once_files.append({.device = st.st_dev, .inode = st.st_ino});
        return;
    }
    Optional<SourceFiles::Entry &> file = files.open(path.data());
    if (!file) {
        diagnostics.issue(DiagnosticId::ErrPpFileNotFound, at)
            .text(header.data() + 1, header.size() - 2);
        return;
    }
    if (kind == DirectiveKind::Import) /* [ext.clang]: included once */
        once_files.append({.device = st.st_dev, .inode = st.st_ino});
    file->system_header = system;
    if (identified && !hiding)
        prefix_files.append({.device = static_cast<uint64_t>(st.st_dev),
                             .inode = static_cast<uint64_t>(st.st_ino),
                             .index = file->index});
    inclusions.append({.file = file,
                       .directory = directory,
                       .conditional_depth = conditionals.size(),
                       .included_at = name.location,
                       .system_header = system,
                       .has_lookahead = false,
                       .lookahead = PreprocessingToken()});
    Inclusion &entered = inclusions.back();
    if (identified)
        entered.guard_state = 1;
    entered.device = st.st_dev;
    entered.inode = st.st_ino;
}

/* in the prefix, the edge from the current file; in the unit, the file and
   all it includes are shown */
bool Preprocessor::file_before(const PrefixFile &a, const PrefixFile &b)
{
    if (a.device != b.device)
        return a.device < b.device;
    return a.inode < b.inode;
}

void Preprocessor::note_include(uint64_t device, uint64_t inode)
{
    if (!hiding) {
        include_edges.append({.device = device,
                              .inode = inode,
                              .from = inclusions.back().file->index});
        return;
    }
    OwnedArray<PrefixFile> work;
    work.append({.device = device, .inode = inode});
    while (!work.empty()) {
        PrefixFile next = work.back();
        work.resize(work.size() - 1);
        const PrefixFile *f = std::lower_bound(
            prefix_files.begin(), prefix_files.end(), next, file_before);
        for (; f != prefix_files.end() && !file_before(next, *f); ++f) {
            if (!hidden_files[f->index])
                continue;
            hidden_files[f->index] = 0;
            const IncludeEdge *e = std::lower_bound(
                include_edges.begin(), include_edges.end(), f->index,
                [](const IncludeEdge &edge, uint32_t from) {
                    return edge.from < from;
                });
            for (; e != include_edges.end() && e->from == f->index; ++e)
                work.append({.device = e->device, .inode = e->inode});
        }
    }
}

void Preprocessor::hide_prefix_files()
{
    if (!files.behavior.prefix_checked)
        return;
    for (const PrefixFile &f : prefix_files) {
        while (hidden_files.size() <= f.index)
            hidden_files.append(0);
        hidden_files[f.index] = 1;
    }
    /* OPTIMIZATION: note_include searches both, at every #include */
    std::sort(prefix_files.begin(), prefix_files.end(), file_before);
    std::sort(include_edges.begin(), include_edges.end(),
              [](const IncludeEdge &a, const IncludeEdge &b) {
                  return a.from < b.from;
              });
    hiding = true;
}

bool Preprocessor::still_hidden(uint64_t device, uint64_t inode) const
{
    PrefixFile file = {.device = device, .inode = inode};
    const PrefixFile *f = std::lower_bound(
        prefix_files.begin(), prefix_files.end(), file, file_before);
    return hiding && f != prefix_files.end() && !file_before(file, *f) &&
           hidden_files[f->index];
}

bool Preprocessor::hidden(SourceLocation location) const
{
    if (files.c_preprocessor)
        return pp::location_is_hidden(&*files.c_preprocessor,
                                      files.c_location(location));
    Optional<const SourceFiles::Entry &> file = files.find(location);
    return file && file->index < hidden_files.size() &&
           hidden_files[file->index];
}

void Preprocessor::note_hidden_use(const char *what, size_t length)
{
    if (!first_hidden_use[0])
        snprintf(first_hidden_use.data(), first_hidden_use.size(), "%.*s",
                 static_cast<int>(length), what);
}

void Preprocessor::note_undefined(uint32_t id)
{
    if (hiding && hidden(identifier_states[id].undefined_at)) {
        size_t length = 0;
        const char *name = files.identifiers.spelling(id, &length);
        note_hidden_use(name, length);
    }
}

void Preprocessor::note_macro_use(int32_t macro)
{
    if (hiding && hidden(macros[static_cast<size_t>(macro)].location)) {
        size_t length = 0;
        const char *name = files.identifiers.spelling(
            macros[static_cast<size_t>(macro)].name, &length);
        note_hidden_use(name, length);
    }
}

/*
 * OPTIMIZATION: the multiple-include guard (clang's MultipleIncludeOpt,
 * the old preprocessor's guard skip in frontend/pp/include.cpp).  A file
 * whose every token and directive lies in one if-section opened by
 *
 *     #ifndef NAME
 *     ...
 *     #endif
 *
 * with no #elif or #else, makes nothing and changes nothing when included
 * again while NAME is defined: [cpp.cond]/13 skips the group, and the file
 * ends.  So it is not opened, read or skipped again.  The state of an
 * inclusion: 0 not watched (the main file, text), 1 nothing seen yet, 2 in
 * the guard's group, 3 after its #endif, 4 not guarded.  Removing these
 * hooks changes no output.
 */
void Preprocessor::guard_token()
{
    Inclusion &in = inclusions.back();
    if (in.guard_state == 1 || in.guard_state == 3)
        in.guard_state = 4;
}

void Preprocessor::guard_directive(DirectiveKind kind)
{
    Inclusion &in = inclusions.back();
    if (in.guard_state == 3)
        in.guard_state = 4;
    if (in.guard_state == 1 && kind != DirectiveKind::Ifndef)
        in.guard_state = 4;
}

void Preprocessor::guard_end_of_file()
{
    Inclusion &in = inclusions.back();
    if (in.guard_state == 3)
        guarded_files.append(
            {.device = in.device, .inode = in.inode, .name = in.guard_name});
}

bool Preprocessor::guard_skips(uint64_t device, uint64_t inode)
{
    for (const GuardedFile &g : guarded_files)
        if (g.device == device && g.inode == inode)
            return identifier_states[g.name].macro >= 0;
    return false;
}

/* #pragma once: the current file is not included again */
void Preprocessor::include_once()
{
    port::FileStat st;
    if (stat_file(inclusions.back().file->name.c_str(), &st) == 0)
        once_files.append({.device = st.st_dev, .inode = st.st_ino});
}

} // namespace cplusplus
