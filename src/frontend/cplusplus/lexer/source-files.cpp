/*
 * source-files.cpp: [lex.separate] Separate translation: source files, and
 * the positions ([cpp.line]) by which a diagnostic names a place in one.
 *
 * [lex.separate]/1: "The text of the program is kept in units called source
 * files in this document."
 */
#include <stdio.h>

#include "common/bytes.h"
#include "frontend/pp/pp.h"
#include "port/memory.h"
#include "port/path.h"
#include "port/fd.h"
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/compile.h"
#include "simd-search.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus
{

/* the padding after the physical characters: lookahead never checks the end */
/* OPTIMIZATION: 64, the widest load of simd-search.h (AVX-512) */
constexpr uint32_t source_file_padding = 64;
static_assert(SourceFile::no_characters.size() == source_file_padding);

/* the characters (already followed by the padding) become the file's */
void SourceFile::take(OwnedArray<char> text, size_t length)
{
    characters = static_cast<OwnedArray<char> &&>(text);
    physical_characters = bytes_of(characters.data());
    size = static_cast<uint32_t>(length);
    index_lines();
}

bool SourceFile::open(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    /* a regular file of 16 KB or more is mapped, as clang's MemoryBuffer
       does: its pages are the page cache's, shared by the build's
       compilers, not copied into each */
    port::FileStat mapped_st{};
    if (port::file_stat(fileno(f), &mapped_st) == 0 &&
        port::mode_is_regular(mapped_st.st_mode) &&
        mapped_st.st_size >= 16384 &&
        static_cast<uint64_t>(mapped_st.st_size) <
            UINT32_MAX - source_file_padding &&
        map(fileno(f), static_cast<size_t>(mapped_st.st_size))) {
        fclose(f);
        name = path;
        index_lines();
        return true;
    }
    /* a regular file is read at once into a buffer of its size and the
       padding (most headers are far smaller than a chunk); anything else,
       and a file that grew meanwhile, chunk by chunk */
    size_t chunk = 65536;
    port::FileStat st{};
    if (port::file_stat(fileno(f), &st) == 0 &&
        port::mode_is_regular(st.st_mode)) {
        /* too big for the 32-bit offsets: refused here, with f closed (the
           array's own limit check would leave it open) */
        if (static_cast<uint64_t>(st.st_size) >=
            UINT32_MAX - source_file_padding) {
            fclose(f);
            return false;
        }
        chunk = static_cast<size_t>(st.st_size) + source_file_padding;
    }
    OwnedArray<char> text;
    size_t length = 0;
    for (;;) {
        size_t n = fread(text.extend(chunk), 1, chunk, f);
        length += n;
        if (n < chunk)
            break;
    }
    fclose(f);
    if (length >= UINT32_MAX - source_file_padding)
        return false;
    /* the characters, then the padding */
    text.resize(length + source_file_padding);
    memset(text.data() + length, 0, source_file_padding);
    name = path;
    take(static_cast<OwnedArray<char> &&>(text), length);
    return true;
}

bool SourceFile::map(int fd, size_t length)
{
    size_t page = port::page_size();
    size_t all = valign_up(length + source_file_padding, page);
    /* the whole range in zero pages, then the file over its front */
    const void *at = port::file_map_padded(fd, length, all);
    if (!at)
        return false;
    mapped = Mapping();
    /* reinterpret_cast: the address mmap returned, kept as a number so that
       "none" is 0 */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    mapped.address = reinterpret_cast<uintptr_t>(at);
    mapped.bytes = all;
    characters = OwnedArray<char>();
    physical_characters = static_cast<const unsigned char *>(at);
    size = static_cast<uint32_t>(length);
    return true;
}

void SourceFile::Mapping::release()
{
    if (address) {
        /* reinterpret_cast: back to what mmap returned */
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
        port::memory_unmap(reinterpret_cast<void *>(address), bytes);
        address = 0;
        bytes = 0;
    }
}

SourceFile::Mapping &SourceFile::Mapping::operator=(Mapping &&other) noexcept
{
    if (this != &other) {
        release();
        address = other.address;
        bytes = other.bytes;
        other.address = 0;
        other.bytes = 0;
    }
    return *this;
}

SourceFile::Mapping::~Mapping()
{
    release();
}

void SourceFile::from_memory(const char *file_name, const char *text,
                             size_t length)
{
    OwnedArray<char> copy;
    char *p = copy.extend(length + source_file_padding);
    memcpy(p, text, length);
    memset(p + length, 0, source_file_padding);
    name = file_name;
    take(static_cast<OwnedArray<char> &&>(copy), length);
}

void SourceFile::reserve(const char *file_name, uint32_t capacity)
{
    OwnedArray<char> zeros;
    char *p = zeros.extend(capacity + source_file_padding);
    memset(p, 0, capacity + source_file_padding);
    name = file_name;
    characters = static_cast<OwnedArray<char> &&>(zeros);
    physical_characters = bytes_of(characters.data());
    size = 0;
    physical_line_starts.clear();
    physical_line_starts.append(0);
}

uint32_t SourceFile::append(const char *text, size_t length)
{
    uint32_t at = size;
    if (at) {
        characters[at] = '\n';
        at++;
        physical_line_starts.append(at);
    }
    memcpy(characters.data() + at, text, length);
    size = at + static_cast<uint32_t>(length);
    return at;
}

/* [lex.phases]/1.1: "introducing new-line characters for end-of-line
   indicators": an end-of-line indicator is LF, CR LF or a lone CR */
void SourceFile::index_lines()
{
    physical_line_starts.clear();
    physical_line_starts.append(0);
    /* OPTIMIZATION: from one end of line to the next (simd-search.h) */
    const unsigned char *p = physical_characters;
    for (uint32_t i = lex_search(LexStop::LineEnd, p, 0); i < size;
         i = lex_search(LexStop::LineEnd, p, i + 1)) {
        unsigned char c = physical_characters[i];
        if (c != '\n' && c != '\r')
            continue;
        if (c == '\r' && physical_characters[i + 1] == '\n')
            i++;
        physical_line_starts.append(i + 1);
    }
}

void SourceFile::add_line_directive(SourceLocation next_line, uint32_t line,
                                    const char *presumed_name, size_t length)
{
    uint32_t lo = 0, hi = physical_line_starts.size();
    while (hi - lo > 1) {
        uint32_t mid = (lo + hi) / 2;
        if (physical_line_starts[mid] <= next_line)
            lo = mid;
        else
            hi = mid;
    }
    size_t offset = presumed_names.size();
    char *copy = presumed_names.extend(length + 1);
    memcpy(copy, presumed_name, length);
    copy[length] = 0;
    presumed_lines.append(
        {.physical_line = lo, .presumed_line = line, .name_offset = offset});
}

/*
 * The physical line and column of a location, or, after a line directive,
 * [cpp.line]/3: "causes the implementation to behave as if the following
 * sequence of source lines begins with a source line that has a line number
 * as specified by the digit sequence" and [cpp.line]/4 "the presumed name of
 * the source file".
 */
SourcePosition SourceFile::position(SourceLocation location) const
{
    uint32_t lo = 0, hi = physical_line_starts.size();
    while (hi - lo > 1) {
        uint32_t mid = (lo + hi) / 2;
        if (physical_line_starts[mid] <= location)
            lo = mid;
        else
            hi = mid;
    }
    SourcePosition p = {.file_name = name,
                        .line = lo + 1,
                        .column = location - physical_line_starts[lo] + 1};
    for (size_t i = presumed_lines.size(); i-- > 0;)
        if (presumed_lines[i].physical_line <= lo) {
            p.line = presumed_lines[i].presumed_line +
                     (lo - presumed_lines[i].physical_line);
            p.file_name = presumed_names.data() + presumed_lines[i].name_offset;
            break;
        }
    return p;
}

} // namespace cplusplus

namespace cplusplus
{

/* ---- [lex.separate]/1: the source files of a translation unit --------- */

namespace
{

/* while a file's lexer runs, the locations it issues are offsets in it */
struct LexingIn {
    DiagnosticConsumer &diagnostics;
    SourceLocation saved;
    LexingIn(DiagnosticConsumer &d, SourceLocation base)
        : diagnostics(d), saved(d.location_base)
    {
        diagnostics.location_base = base;
    }
    ~LexingIn()
    {
        diagnostics.location_base = saved;
    }
};

} // namespace

SourceFiles::SourceFiles(const ImplementationDefinedBehavior &b,
                         DiagnosticConsumer &d)
    : behavior(b), diagnostics(d), conversion(b, d, LexerOptions())
{
    conversion.file.from_memory("", "", 0);
    conversion.lex.files = *this;
    conversion.lex.rounded_literals = &rounded_literals;
}

void SourceFiles::share_from(const SourceFiles &base)
{
    base_files = base;
    base_count = base.size();
    base_next_base = base.next_base;
    next_base = base.next_base;
    file_options = base.file_options;
    floating_point_pragma = base.floating_point_pragma;
    floating_point_pragma_seen = base.floating_point_pragma_seen;
    floating_point_pragma_stack.clone_from(base.floating_point_pragma_stack);
    layout_pragma = base.layout_pragma;
    pack_pragma = base.pack_pragma;
    ms_struct_pragma = base.ms_struct_pragma;
    other_layout_pragma = base.other_layout_pragma;
    displacement_stack.clone_from(base.displacement_stack);
    pack_stack.clone_from(base.pack_stack);
    pack_labels.clone_from(base.pack_labels);
    pack_label_names.clear();
    if (base.pack_label_names.size())
        common::buffer_append(pack_label_names.get(),
                              base.pack_label_names.data(),
                              base.pack_label_names.size());
    target_strings.clear();
    if (base.target_strings.size())
        common::buffer_append(target_strings.get(), base.target_strings.data(),
                              base.target_strings.size());
    target_pragma = base.target_pragma;
    target_stack.clone_from(base.target_stack);
    visibility_pragma = base.visibility_pragma;
    visibility_stack.clone_from(base.visibility_stack);
    visibility_pushes = base.visibility_pushes;
    symbol_pragmas.clone_from(base.symbol_pragmas);
    system_markers.clone_from(base.system_markers);
    scratch_space = 0;
    scratch_capacity = 0;
    conversion.lex.share_from(base.conversion.lex);
    /* a name keeps the number the prefix's tree and tables hold */
    identifiers.clone_from(base.identifiers);
}

void SourceFiles::place(Entry &e)
{
    e.base = next_base;
    bases.append(next_base);
    e.index = base_count + files.size() - 1;
    e.lex.files = *this;
    /* one location past the end: the end of file has a place of its own */
    next_base += e.file.size + 1;
}

const char *SourceFiles::on_disk(const char *path, OwnedBuffer &storage) const
{
    if (!*directory || port::path_is_absolute(path))
        return path;
    storage.clear();
    print(storage.get(), directory, "/", path);
    common::buffer_append(storage.get(), "", 1);
    return storage.data();
}

Optional<SourceFiles::Entry &> SourceFiles::open(const char *path)
{
    return open(path, file_options);
}

Optional<SourceFiles::Entry &> SourceFiles::open(const char *path,
                                                 LexerOptions o)
{
    SourceFile read;
    OwnedBuffer storage;
    if (!read.open(on_disk(path, storage)))
        return none_value;
    Entry &e = files.make(behavior, diagnostics, o);
    e.file = std::move(read);
    e.name = OwnedString(path, strlen(path));
    e.file.name = e.name.c_str();
    place(e);
    return e;
}

SourceFiles::Entry &SourceFiles::scratch_text(const char *text, size_t length)
{
    /* (a new-line before the text, and the size of a location) */
    size_t needed = length + 1;
    if (!scratch_space ||
        files[scratch_space - 1].file.size + needed > scratch_capacity) {
        uint32_t capacity = 64 * 1024;
        if (needed > capacity)
            capacity = static_cast<uint32_t>(needed);
        Entry &e = files.make(behavior, diagnostics, file_options);
        e.name = OwnedString("<scratch space>", 15);
        e.file.reserve(e.name.c_str(), capacity);
        e.scratch = true;
        /* (its whole capacity a range of locations) */
        e.base = next_base;
        bases.append(next_base);
        e.index = base_count + files.size() - 1;
        e.lex.files = *this;
        next_base += capacity + 1;
        scratch_space = files.size();
        scratch_capacity = capacity;
    }
    Entry &e = files[scratch_space - 1];
    e.lex.restart(e.file.append(text, length));
    return e;
}

SourceFiles::Entry &SourceFiles::add_text(const char *name, const char *text,
                                          size_t length, bool scratch,
                                          LexerOptions o)
{
    Entry &e = files.make(behavior, diagnostics, o);
    e.name = OwnedString(name, strlen(name));
    e.file.from_memory(e.name.c_str(), text, length);
    e.scratch = scratch;
    place(e);
    return e;
}

PreprocessingToken SourceFiles::next(Entry &e, bool header_name_permitted)
{
    LexingIn in(diagnostics, e.base);
    PreprocessingToken t;
    if (header_name_permitted)
        t = e.lex.next_allowing_header_name();
    else
        t = e.lex.next();
    t.location += e.base;
    return t;
}

void SourceFiles::mark_system_header(SourceLocation location, bool system)
{
    SystemMarker m;
    m.from = location;
    m.system = system;
    system_markers.append(m);
}

bool SourceFiles::in_main_file(SourceLocation location) const
{
    if (c_preprocessor)
        return pp::location_is_in_main_file(&*c_preprocessor,
                                            c_location(location));
    Optional<const Entry &> file = find(location);
    return !file || file->main;
}

SourceLocation SourceFiles::c_location(SourceLocation location) const
{
    if (location < OWN_LOCATIONS)
        return location;
    Optional<const Entry &> e = find(location);
    if (!e || !e->c_origin)
        return 0;
    if (!e->c_origin_exact)
        return e->c_origin;
    return e->c_origin + (location - e->base);
}

void SourceFiles::prefix_declared_in_scope(SourceLocation location) const
{
    if (c_preprocessor)
        pp::prefix_declared_in_scope(&*c_preprocessor, c_location(location));
}

void SourceFiles::prefix_path_read(SourceLocation location) const
{
    if (c_preprocessor)
        pp::prefix_path_read(&*c_preprocessor, c_location(location));
}

Optional<const char *> SourceFiles::prefix_file(SourceLocation location) const
{
    if (!c_preprocessor)
        return none_value;
    const char *path =
        pp::prefix_file_at(&*c_preprocessor, c_location(location));
    if (!path)
        return none_value;
    return path;
}

uint64_t SourceFiles::prefix_section(SourceLocation location) const
{
    if (!c_preprocessor)
        return UINT64_MAX;
    return pp::prefix_section_at(&*c_preprocessor, c_location(location));
}

uint64_t SourceFiles::prefix_order(uint64_t section) const
{
    return pp::prefix_order(&*c_preprocessor, section);
}

bool SourceFiles::in_system_header(SourceLocation location) const
{
    if (c_preprocessor)
        return pp::location_is_in_system_header(&*c_preprocessor,
                                                c_location(location));
    Optional<const Entry &> e = find(location);
    if (!e)
        return false;
    /* the last line marker before location in its file */
    for (size_t i = system_markers.size(); i-- > 0;)
        if (system_markers[i].from <= location &&
            system_markers[i].from >= e->base)
            return system_markers[i].system;
    return e->system_header;
}

Optional<const SourceFiles::Entry &>
SourceFiles::find(SourceLocation location) const
{
    /* a location below the prefix's end is in one of the prefix's files */
    const SourceFiles *from = this;
    size_t *cache = &last_found;
    if (base_files && location < base_next_base) {
        from = &base_files.value();
        cache = &last_base_found;
    }
    size_t lo = 0, hi = from->bases.size();
    if (!hi || location < from->bases[0])
        return none_value;
    size_t k = *cache;
    if (k < hi && from->bases[k] <= location &&
        (k + 1 == hi || location < from->bases[k + 1]))
        return from->files[k];
    while (hi - lo > 1) {
        size_t mid = (lo + hi) / 2;
        if (from->bases[mid] <= location)
            lo = mid;
        else
            hi = mid;
    }
    *cache = lo;
    return from->files[lo];
}

SourceLocation SourceFiles::included_from(SourceLocation location) const
{
    if (!c_preprocessor)
        return 0;
    return pp::location_included_from(&*c_preprocessor, c_location(location));
}

SourcePosition SourceFiles::position(SourceLocation location) const
{
    if (c_preprocessor) {
        const char *name = "";
        uint32_t length = 0;
        SourcePosition p = {};

        if (!pp::location_describe(&*c_preprocessor, c_location(location),
                                   &name, &length, &p.line, &p.column))
            return {.file_name = "<unknown>", .line = 0, .column = 0};
        p.file_name = name; /* (NUL terminated) */
        return p;
    }
    Optional<const Entry &> e = find(location);
    if (!e)
        return {.file_name = "<unknown>", .line = 0, .column = 0};
    return e->file.position(location - e->base);
}

SourceLocation
SourceFiles::first_character(const PreprocessingToken &token) const
{
    Optional<const Entry &> e = find(token.location);
    if (!e || e->scratch)
        return token.location;
    Lexer::TranslationCharacter c = e->lex.peek(token.location - e->base);
    if (!c.extent)
        return token.location;
    return token.location + c.extent - 1;
}

size_t SourceFiles::spelling(const PreprocessingToken &token,
                             common::Buffer *out) const
{
    Optional<const Entry &> e = find(token.location);
    if (!e)
        return 0;
    PreprocessingToken local = token;
    local.location -= e->base;
    return e->lex.spelling_in_file(local, out);
}

Token SourceFiles::convert(const PreprocessingToken &token)
{
    return conversion.lex.convert(token);
}

Token SourceFiles::convert_string_literals(const PreprocessingToken *pieces,
                                           size_t count)
{
    return conversion.lex.convert_string_literals(pieces, count);
}

uint64_t SourceFiles::pragmas_hash() const
{
    uint64_t hash = common::hash_combine(
        0, uint64_t{layout_pragma.alignment_limit} |
               uint64_t{layout_pragma.displacement} << 8 |
               uint64_t{layout_pragma.unknown} << 16 |
               uint64_t{layout_pragma.initializer_segment} << 17 |
               uint64_t{pack_pragma} << 24 | uint64_t{target_pragma} << 32);
    hash = common::hash_combine(hash,
                                static_cast<uint64_t>(floating_point_pragma));
    /* (each with its length: one's end is not another's beginning) */
    hash = common::hash_combine(hash, pack_stack.size());
    for (uint32_t i = 0; i < pack_stack.size(); i++)
        hash = common::hash_combine(hash, uint64_t{pack_labels[i]} << 8 |
                                              pack_stack[i]);
    hash = common::hash_combine(hash, displacement_stack.size());
    for (uint8_t displacement : displacement_stack)
        hash = common::hash_combine(hash, displacement);
    hash = common::hash_combine(hash, target_stack.size());
    for (uint32_t target : target_stack)
        hash = common::hash_combine(hash, target);
    hash = common::hash_combine(hash, floating_point_pragma_stack.size());
    for (FloatingRoundingMode mode : floating_point_pragma_stack)
        hash = common::hash_combine(hash, static_cast<uint64_t>(mode));
    return hash;
}

uint64_t SourceFiles::visibility_hash() const
{
    uint64_t hash =
        common::hash_combine(visibility_stack.size(),
                             static_cast<uint64_t>(visibility_pragma.value));
    for (const VisibilityPragma &visibility : visibility_stack)
        hash =
            common::hash_combine(hash, static_cast<uint64_t>(visibility.value));
    return hash;
}

void SourceFiles::prefix_diagnostics_read(SourceLocation location) const
{
    if (c_preprocessor)
        pp::prefix_diagnostics_read(&*c_preprocessor, c_location(location));
}

bool SourceFiles::pragmas_in_effect() const
{
    return !(layout_pragma == LayoutPragmas()) || target_pragma ||
           visibility_pragma.push ||
           /* (seen: the lowering of the whole unit goes by it) */
           floating_point_pragma_seen || !pack_stack.empty() ||
           !displacement_stack.empty() || !target_stack.empty() ||
           !visibility_stack.empty() || !floating_point_pragma_stack.empty();
}

} // namespace cplusplus
