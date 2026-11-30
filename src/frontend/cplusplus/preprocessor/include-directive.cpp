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
#include <sys/stat.h>

#include "../cplusplus-internal.h"

namespace cplusplus
{

namespace
{

/* the place of a directory in the search: -iquote first, then -I,
   -isystem, -idirafter, each in command line order */
unsigned search_rank(include_search s)
{
    return static_cast<unsigned>(s);
}

} // namespace

int preprocessor::stat_file(const char *path, struct stat *st) const
{
    owned_buffer storage;
    const char *real = files.on_disk(path, storage);
    if (options.probe)
        options.probe(options.probe_context, real);
    return stat(real, st);
}

void preprocessor::note_dependency(const char *path, bool system)
{
    if (options.dependency)
        options.dependency(options.dependency_context, path, system);
}

/*
 * [cpp.include]/2-3: the file named by a header-name's characters between
 * the delimiters, searched for from the directory after after_directory
 * (clang's #include_next), its path in `path`.  [cpp.include]/3: "If this
 * search is not supported, or if the search fails, the directive is
 * reprocessed as if it read # include < h-char-sequence > new-line".
 */
/* a header unit's search path input: how many leading directories of the
   search a lookup depended on (all of them when it failed), as the C
   preprocessor's header cache does (frontend/pp/header-cache-key.cpp) */
bool preprocessor::find_header(const char *name, size_t length, bool angled,
                               int32_t after_directory, owned_buffer &path,
                               int32_t *directory, bool *system)
{
    bool found = find_header_search(name, length, angled, after_directory, path,
                                    directory, system);
    if (!unit_frames.empty()) {
        uint32_t depth =
            static_cast<uint32_t>(options.include_directories.size());
        if (found && *directory >= 0)
            depth = static_cast<uint32_t>(*directory) + 1;
        else if (found)
            depth = 0;
        unit_note_search(depth);
    }
    return found;
}

bool preprocessor::find_header_search(const char *name, size_t length,
                                      bool angled, int32_t after_directory,
                                      owned_buffer &path, int32_t *directory,
                                      bool *system)
{
    struct stat st;
    *directory = -1;
    *system = false;
    path.clear();
    if (length && name[0] == '/') {
        vbuffer_append(path.get(), name, length);
        vbuffer_append(path.get(), "", 1);
        return stat_file(path.data(), &st) == 0 && S_ISREG(st.st_mode);
    }
    if (!angled && after_directory < 0 && !inclusions.empty()) {
        /* the directory of the file containing the directive */
        const char *includer = inclusions.back().file->name.c_str();
        const char *slash = strrchr(includer, '/');
        if (slash)
            vbuffer_append(path.get(), includer,
                           static_cast<size_t>(slash - includer));
        else
            vbuffer_append(path.get(), ".", 1);
        vbuffer_append(path.get(), "/", 1);
        vbuffer_append(path.get(), name, length);
        vbuffer_append(path.get(), "", 1);
        if (stat_file(path.data(), &st) == 0 && S_ISREG(st.st_mode)) {
            *system = inclusions.back().system_header;
            return true;
        }
    }
    const auto &dirs = options.include_directories;
    int32_t position = 0;
    for (unsigned rank = 0; rank < 4; rank++)
        for (size_t i = 0; i < dirs.size(); i++) {
            if (search_rank(dirs[i].search) != rank)
                continue;
            int32_t here = position++;
            if (here <= after_directory)
                continue;
            if (angled && dirs[i].search == include_search::quote)
                continue;
            path.clear();
            size_t n = strlen(dirs[i].path);
            vbuffer_append(path.get(), dirs[i].path, n);
            if (n && dirs[i].path[n - 1] != '/')
                vbuffer_append(path.get(), "/", 1);
            vbuffer_append(path.get(), name, length);
            vbuffer_append(path.get(), "", 1);
            if (stat_file(path.data(), &st) == 0 && S_ISREG(st.st_mode)) {
                *directory = here;
                *system = dirs[i].search == include_search::system ||
                          dirs[i].search == include_search::after;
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
bool preprocessor::header_name_from_tokens(const preprocessing_token &first,
                                           owned_buffer &header,
                                           source_location *at)
{
    owned_array<preprocessing_token> line;
    line.append(first);
    for (preprocessing_token t = directive_token(); !is_end(t);
         t = directive_token())
        line.append(t);
    size_t depth = contexts.size();
    push_tokens(line.data(), line.size(), -1, true);
    owned_array<preprocessing_token> expanded;
    for (preprocessing_token t; read_expanded(t);)
        expanded.append(t);
    while (contexts.size() > depth)
        pop_context();
    header.clear();
    if (expanded.empty()) {
        diagnostics.issue(diagnostic_id::err_pp_expects_filename,
                          directive_end);
        return false;
    }
    *at = expanded[0].location;
    size_t used = 1;
    if (expanded[0].kind == preprocessing_token_kind::string_literal &&
        expanded[0].prefix == encoding_prefix::none && !expanded[0].raw)
        files.spelling(expanded[0], header.get());
    else if (is_operator(expanded[0], preprocessing_op_or_punc::LESS)) {
        vbuffer_append(header.get(), "<", 1);
        for (;; used++) {
            if (used == expanded.size()) {
                diagnostics.issue(diagnostic_id::err_pp_expects_filename,
                                  expanded[0].location);
                return false;
            }
            const preprocessing_token &t = expanded[used];
            if (is_operator(t, preprocessing_op_or_punc::GREATER)) {
                vbuffer_append(header.get(), ">", 1);
                used++;
                break;
            }
            if (t.after_white_space && used > 1)
                vbuffer_append(header.get(), " ", 1);
            files.spelling(t, header.get());
        }
    } else {
        diagnostics.issue(diagnostic_id::err_pp_expects_filename,
                          expanded[0].location);
        return false;
    }
    if (used < expanded.size())
        diagnostics.issue(diagnostic_id::ext_pp_extra_tokens_at_eol,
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
void preprocessor::directive_include(const preprocessing_token &name,
                                     directive_kind kind)
{
    owned_buffer directive;
    files.spelling(name, directive.get());
    char directive_text[16];
    snprintf(directive_text, sizeof directive_text, "%.*s",
             static_cast<int>(directive.size()), directive.data());
    /* [ext:gnu_include_next], [ext:clang_import_directive] */
    if (kind == directive_kind::include_next)
        diagnostics.issue(diagnostic_id::ext_pp_include_next_directive,
                          name.location);
    if (kind == directive_kind::import)
        diagnostics.issue(diagnostic_id::ext_pp_import_directive,
                          name.location);

    preprocessing_token t = directive_token(true);
    owned_buffer header;
    source_location at = t.location;
    if (is_end(t)) {
        diagnostics.issue(diagnostic_id::err_pp_expects_filename, t.location);
        return;
    }
    if (t.kind == preprocessing_token_kind::header_name) {
        files.spelling(t, header.get());
        expect_end_of_directive(directive_text);
    } else if (!header_name_from_tokens(t, header, &at))
        return;
    if (header.size() <= 2) {
        diagnostics.issue(diagnostic_id::err_pp_empty_filename, at);
        return;
    }
    bool angled = header.data()[0] == '<';
    int32_t after = -1;
    if (kind == directive_kind::include_next) /* [ext.gnu] */
        after = include_next_start(name);

    owned_buffer path;
    int32_t directory;
    bool system;
    if (!find_header(header.data() + 1, header.size() - 2, angled, after, path,
                     &directory, &system)) {
        diagnostics.issue(diagnostic_id::err_pp_file_not_found, at)
            .text(header.data() + 1, header.size() - 2);
        return;
    }
    unit_record_include(header.data() + 1, header.size() - 2, angled, kind,
                        name.location);
    include_found(path.data(), directory, system, kind, name.location, at,
                  header.data() + 1, header.size() - 2);
}

/* the rest of an #include once its header is found: also what a header
   unit's replay does for the #include it recorded */
void preprocessor::include_found(const char *path, int32_t directory,
                                 bool system, directive_kind kind,
                                 source_location name_location,
                                 source_location at, const char *spelled,
                                 size_t spelled_length)
{
    /* [cpp.include]/6: "up to an implementation-defined nesting limit" */
    if (include_limit_reached)
        return;
    if (inclusions.size() > options.include_nesting_limit) {
        /* [impl.clang] once, and no file is included after it (an
           inclusion cycle ends) */
        diagnostics.issue(diagnostic_id::err_pp_include_too_deep, at);
        include_limit_reached = true;
        return;
    }
    struct stat st;
    /* OPTIMIZATION: the guard only for a file stat identifies */
    bool identified = stat_file(path, &st) == 0;
    /* before a skip below: a file included again is still depended on */
    note_dependency(path, system);
    for (const included_once &o : once_files)
        if (o.device == static_cast<uint64_t>(st.st_dev) &&
            o.inode == static_cast<uint64_t>(st.st_ino))
            return;
    /* [ext.clang] #import: not a file entered before, the main file too */
    if (kind == directive_kind::import)
        for (const included_once &o : entered_files)
            if (o.device == static_cast<uint64_t>(st.st_dev) &&
                o.inode == static_cast<uint64_t>(st.st_ino))
                return;
    entered_files.append(
        {static_cast<uint64_t>(st.st_dev), static_cast<uint64_t>(st.st_ino)});
    /* OPTIMIZATION: the multiple-include guard; a file it skips was opened
       before, so an #import of it is recorded as if entered */
    if (identified && guard_skips(static_cast<uint64_t>(st.st_dev),
                                  static_cast<uint64_t>(st.st_ino))) {
        if (kind == directive_kind::import)
            once_files.append({static_cast<uint64_t>(st.st_dev),
                               static_cast<uint64_t>(st.st_ino)});
        return;
    }
    source_files::entry *file = files.open(path);
    if (!file) {
        diagnostics.issue(diagnostic_id::err_pp_file_not_found, at)
            .text(spelled, spelled_length);
        return;
    }
    if (kind == directive_kind::import) /* [ext.clang]: included once */
        once_files.append({static_cast<uint64_t>(st.st_dev),
                           static_cast<uint64_t>(st.st_ino)});
    file->system_header = system;
    file->identified = identified;
    file->device = static_cast<uint64_t>(st.st_dev);
    file->inode = static_cast<uint64_t>(st.st_ino);
    if (identified && options.header_units)
        identified_add(*file);
    inclusions.append({file, directory,
                       static_cast<uint32_t>(conditionals.size()),
                       name_location, system, false, preprocessing_token()});
    inclusion &entered = inclusions.back();
    if (identified)
        entered.guard_state = 1;
    entered.device = static_cast<uint64_t>(st.st_dev);
    entered.inode = static_cast<uint64_t>(st.st_ino);
    entered.macros_at_entry = static_cast<uint32_t>(macros.size());
    entered.inputs_begin = static_cast<uint32_t>(header_input_reads.size());
    if (options.header_units && identified)
        unit_begin(entered);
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
void preprocessor::guard_token()
{
    inclusion &in = inclusions.back();
    if (in.guard_state == 1 || in.guard_state == 3)
        in.guard_state = 4;
}

void preprocessor::guard_directive(directive_kind kind)
{
    inclusion &in = inclusions.back();
    if (in.guard_state == 3)
        in.guard_state = 4;
    if (in.guard_state == 1 && kind != directive_kind::ifndef)
        in.guard_state = 4;
}

void preprocessor::guard_end_of_file()
{
    inclusion &in = inclusions.back();
    if (in.guard_state == 3)
        guarded_files.append({in.device, in.inode, in.guard_name});
}

bool preprocessor::guard_skips(uint64_t device, uint64_t inode)
{
    for (const guarded_file &g : guarded_files)
        if (g.device == device && g.inode == inode)
            return identifiers[g.name].macro >= 0;
    return false;
}

/* #pragma once: the current file is not included again */
void preprocessor::include_once()
{
    struct stat st;
    if (stat_file(inclusions.back().file->name.c_str(), &st) == 0)
        once_files.append({static_cast<uint64_t>(st.st_dev),
                           static_cast<uint64_t>(st.st_ino)});
    unit_record_pragma(unit_pragma_kind::once);
}

} // namespace cplusplus
