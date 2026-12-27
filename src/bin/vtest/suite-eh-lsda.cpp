/*
 * The eh-lsda suite: the C++ tests of src/test/eh (cxx_NAME.cpp), the old `src/scripts/vcc-eh.py --lsda` and the
 * -fvir-report marker checks of vcc-eh.py.
 *
 *   - exception tables: each test is compiled at -O0 (-fexceptions) and the .gcc_except_table of the object is
 *     read as structure (the Itanium personality's LSDA, GCC's format, LLVM's EHStreamer): for each function the
 *     handlers its call sites reach, `catch TYPE`, `catch ...` and `filter(TYPE, ...)`, not offsets or
 *     encodings.  The expectation NAME.lsda next to the test is clang++'s, taken once (`vtest --snapshot eh-lsda`,
 *     which needs clang++; never --bless, which would write vcc's own).  A function with no handler has no line;
 *     a catch (...) whose pad only calls std::terminate (or clang's __clang_call_terminate) is a terminate pad,
 *     not a handler.  Cleanup regions and call-site order are the code generator's and not compared (the Python
 *     reported them as notes).
 *   - `// eh-prebuilt: SYMBOL` and `// eh-refused: NAME` in a test: -fvir-report says `vir: SYMBOL: prebuilt` or
 *     `vir: NAME: not prebuilt` (what the direct lowering builds, or declines).
 * The object is read in this process; relocations tie each FDE to its function and its LSDA, and the type
 * table's entries to their _ZTI symbols.
 */
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include "collect.h"
#include <algorithm>
#include <array>
#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

struct Section {
    char *name = nullptr;
    uint32_t name_offset = 0;
    uint32_t type = 0;
    uint64_t offset = 0;
    uint64_t size = 0;
    uint32_t link = 0;
    uint32_t info = 0;
};

struct Symbol {
    char *name = nullptr;
    int type = 0;
    int section = 0;
    uint64_t value = 0;
};

struct Relocation {
    int section = 0; /* the section it applies to */
    uint64_t offset = 0;
    uint32_t symbol = 0;
    int64_t addend = 0;
};

struct Target {
    enum class Kind { None, Place, Name } kind = Kind::None;
    int section = 0;
    uint64_t offset = 0;
    char *name = nullptr;
};

struct Object {
    char *bytes = nullptr;
    size_t size = 0;
    common::vector<Section> sections;
    common::vector<Symbol> symbols;
    common::vector<Relocation> relocations;
};

struct Bytes {
    const unsigned char *data = nullptr;
    size_t size = 0;
    bool bad = false;
    unsigned at(size_t p)
    {
        if (p >= size) {
            bad = true;
            return 0;
        }
        return data[p];
    }
};

/* the bytes of a section */
Bytes section_bytes(const Object &o, const Section &sec)
{
    Bytes s;
    s.data = static_cast<const unsigned char *>(
        static_cast<const void *>(o.bytes + sec.offset));
    s.size = sec.size;
    return s;
}

uint64_t uleb(Bytes &s, size_t &p)
{
    uint64_t v = 0;
    unsigned shift = 0;
    for (;;) {
        unsigned c = s.at(p++);
        if (shift < 64)
            v |= static_cast<uint64_t>(c & 0x7f) << shift;
        shift += 7;
        if (c < 0x80 || s.bad)
            return v;
    }
}

int64_t sleb(Bytes &s, size_t &p)
{
    uint64_t v = 0;
    unsigned shift = 0;
    for (;;) {
        unsigned c = s.at(p++);
        if (shift < 64)
            v |= static_cast<uint64_t>(c & 0x7f) << shift;
        shift += 7;
        if (c < 0x80 || s.bad) {
            if ((c & 0x40) && shift < 64)
                v |= ~static_cast<uint64_t>(0) << shift;
            return static_cast<int64_t>(v);
        }
    }
}

/* the size of a DW_EH_PE value's fixed forms; 0 for the variable ones (uleb, sleb) and unknown */
size_t encoded_size(unsigned enc)
{
    switch (enc & 0x0f) {
    case 0x00:
    case 0x04:
    case 0x0c:
        return 8;
    case 0x02:
    case 0x0a:
        return 2;
    case 0x03:
    case 0x0b:
        return 4;
    default:
        return 0;
    }
}

/* the value of a DW_EH_PE-encoded field at p (a relocated one reads as its bytes) */
int64_t encoded(Bytes &s, size_t &p, unsigned enc)
{
    unsigned form = enc & 0x0f;
    if (enc == 0xff)
        return 0;
    if (form == 0x01)
        return static_cast<int64_t>(uleb(s, p));
    if (form == 0x09)
        return sleb(s, p);
    size_t n = encoded_size(enc);
    if (!n) {
        s.bad = true;
        return 0;
    }
    uint64_t v = 0;
    for (size_t k = 0; k < n; k++)
        v |= static_cast<uint64_t>(s.at(p + k)) << (8 * k);
    p += n;
    if (form >= 0x09 && n < 8 && (v >> (8 * n - 1)))
        v |= ~static_cast<uint64_t>(0) << (8 * n);
    return static_cast<int64_t>(v);
}

bool object_read(const char *path, Object *o)
{
    o->bytes = file_text(path, &o->size);
    if (!o->bytes || o->size < sizeof(Elf64_Ehdr))
        return false;
    auto header = load_at<Elf64_Ehdr>(o->bytes, 0);
    if (memcmp(o->bytes, ELFMAG, SELFMAG) || header.e_ident[EI_CLASS] != 2 ||
        header.e_ident[EI_DATA] != 1)
        return false;
    for (int i = 0; i < header.e_shnum; i++) {
        uint64_t at =
            header.e_shoff + static_cast<uint64_t>(i) * sizeof(Elf64_Shdr);
        if (at + sizeof(Elf64_Shdr) > o->size)
            return false;
        auto sh = load_at<Elf64_Shdr>(o->bytes, at);
        Section &s = o->sections.emplace_back();
        s.name_offset = sh.sh_name;
        s.type = sh.sh_type;
        s.offset = sh.sh_offset;
        s.size = sh.sh_size;
        s.link = sh.sh_link;
        s.info = sh.sh_info;
        if (s.type != SHT_NOBITS &&
            (s.offset > o->size || s.size > o->size - s.offset))
            return false;
    }
    if (header.e_shstrndx >= std::ssize(o->sections))
        return false;
    const Section &names = o->sections[header.e_shstrndx];
    for (int i = 0; i < std::ssize(o->sections); i++) {
        uint64_t at = o->sections[i].name_offset;
        o->sections[i].name = const_cast<char *>("");
        if (at < names.size)
            o->sections[i].name = o->bytes + names.offset + at;
    }
    for (int i = 0; i < std::ssize(o->sections); i++) {
        const Section &s = o->sections[i];
        if (s.type == SHT_SYMTAB && s.link < o->sections.size()) {
            const Section &strings = o->sections[static_cast<int>(s.link)];
            for (uint64_t k = 0; k < s.size / sizeof(Elf64_Sym); k++) {
                auto sym = load_at<Elf64_Sym>(o->bytes,
                                              s.offset + k * sizeof(Elf64_Sym));
                Symbol &out = o->symbols.emplace_back();
                out.name = const_cast<char *>("");
                if (sym.st_name < strings.size)
                    out.name = o->bytes + strings.offset + sym.st_name;
                out.type = ELF64_ST_TYPE(sym.st_info);
                out.section = sym.st_shndx;
                out.value = sym.st_value;
            }
        }
    }
    for (int i = 0; i < std::ssize(o->sections); i++) {
        const Section &s = o->sections[i];
        if (s.type != SHT_RELA)
            continue;
        for (uint64_t k = 0; k < s.size / sizeof(Elf64_Rela); k++) {
            auto r = load_at<Elf64_Rela>(o->bytes,
                                         s.offset + k * sizeof(Elf64_Rela));
            if (ELF64_R_TYPE(r.r_info) == 0)
                continue;
            Relocation &out = o->relocations.emplace_back();
            out.section = static_cast<int>(s.info);
            out.offset = r.r_offset;
            out.symbol = ELF64_R_SYM(r.r_info);
            out.addend = r.r_addend;
        }
    }
    return true;
}

const Relocation *relocation_at(const Object &o, int section, uint64_t offset)
{
    for (int i = 0; i < std::ssize(o.relocations); i++) {
        if (o.relocations[i].section == section &&
            o.relocations[i].offset == offset)
            return &o.relocations[i];
    }
    return nullptr;
}

/* the section and offset, or the symbol's name, a relocation at section+offset refers to */
Target target_of(const Object &o, int section, uint64_t offset)
{
    Target t;
    const Relocation *r = relocation_at(o, section, offset);
    if (!r || r->symbol >= o.symbols.size())
        return t;
    const Symbol &sym = o.symbols[static_cast<int>(r->symbol)];
    bool place =
        sym.type == STT_SECTION || (sym.section && sym.type == STT_FUNC);
    if (place) {
        t.kind = Target::Kind::Place;
        t.section = sym.section;
        t.offset = sym.value + static_cast<uint64_t>(r->addend);
        return t;
    }
    t.kind = Target::Kind::Name;
    t.name = sym.name;
    return t;
}

/* the name of a symbol defined at section+offset (a function first), else section+offset */
char *function_at(const Object &o, int section, uint64_t offset)
{
    const Symbol *named = nullptr;
    for (int i = 0; i < std::ssize(o.symbols); i++) {
        const Symbol &s = o.symbols[i];
        bool here = s.section == section && s.value == offset &&
                    s.type != STT_SECTION && *s.name;
        if (!here)
            continue;
        if (!named || (named->type != STT_FUNC && s.type == STT_FUNC))
            named = &s;
    }
    if (named)
        return named->name;
    const char *sec = "";
    if (section >= 0 && section < std::ssize(o.sections))
        sec = o.sections[section].name;
    return text_format("%s+%#llx", sec,
                       static_cast<unsigned long long>(offset));
}

struct Action {
    enum class Kind { Catch, Filter, Cleanup } kind = Kind::Cleanup;
    char *type = nullptr; /* Catch: the _ZTI symbol, null for catch (...) */
    common::vector<char *> types; /* Filter */
};

/* whether the landing pad at function+pad only terminates: __clang_call_terminate, or __cxa_begin_catch then
   std::terminate */
bool terminates(const Object &o, int section, uint64_t function, uint64_t pad)
{
    std::array<const char *, 2> calls = {};
    int count = 0;
    uint64_t from = function + pad;
    uint64_t last = 0;
    bool first = true;
    while (count < 2) {
        const Relocation *best = nullptr;
        for (int i = 0; i < std::ssize(o.relocations); i++) {
            const Relocation &r = o.relocations[i];
            bool later = first || r.offset > last;
            if (r.section == section && r.offset >= from && later &&
                (!best || r.offset < best->offset))
                best = &r;
        }
        if (!best)
            break;
        first = false;
        last = best->offset;
        const char *name = "";
        if (best->symbol < o.symbols.size())
            name = o.symbols[static_cast<int>(best->symbol)].name;
        calls[static_cast<size_t>(count++)] = name;
    }
    if (count >= 1 && !strcmp(calls[0], "__clang_call_terminate"))
        return true;
    return count == 2 && !strcmp(calls[0], "__cxa_begin_catch") &&
           !strcmp(calls[1], "_ZSt9terminatev");
}

int compare_text(const void *a, const void *b)
{
    return strcmp(*static_cast<char *const *>(a),
                  *static_cast<char *const *>(b));
}

struct Lsda {
    const Object *object = nullptr;
    int section = 0;
    Bytes bytes;
    unsigned type_encoding = 0xff;
    size_t type_base = 0;
};

/* the type_info a type-table entry names: its _ZTI symbol (through the indirect slot), null for catch (...) */
char *type_entry(const Lsda &l, uint64_t index)
{
    const Object &o = *l.object;
    size_t width = encoded_size(l.type_encoding);
    size_t at = l.type_base - index * width;
    Target t = target_of(o, l.section, at);
    if (t.kind == Target::Kind::Place && (l.type_encoding & 0x80))
        t = target_of(o, t.section, t.offset);
    if (t.kind == Target::Kind::None)
        return nullptr;
    char *name = t.name;
    if (t.kind == Target::Kind::Place)
        name = function_at(o, t.section, t.offset);
    if (!strncmp(name, "DW.ref.", 7))
        name += 7;
    return name;
}

void filter_clause(Action &a, common::vector<char *> *out)
{
    common::vector<char *> names;
    for (int k = 0; k < std::ssize(a.types); k++) {
        if (a.types[k])
            names.push_back(a.types[k]);
        else
            names.push_back(const_cast<char *>("?"));
    }
    qsort(names.data(), names.size(), sizeof(char *), compare_text);
    char *list = text_dup("");
    for (int k = 0; k < std::ssize(names); k++) {
        const char *separator = ", ";
        if (!k)
            separator = "";
        list = text_format("%s%s%s", list, separator, names[k]);
    }
    out->push_back(text_format("filter(%s)", list));
}

/* the chain of actions that starts at the action table's byte `action` (1 based) */
void chain_read(Lsda &l, size_t actions, uint64_t action,
                common::vector<Action> *chain)
{
    Bytes &s = l.bytes;
    size_t q = actions + action - 1;
    for (int guard = 0; guard < 1000 && !s.bad; guard++) {
        int64_t filter = sleb(s, q);
        size_t next_at = q;
        int64_t next = sleb(s, q);
        Action &a = chain->emplace_back();
        if (filter > 0) {
            a.kind = Action::Kind::Catch;
            a.type = type_entry(l, static_cast<uint64_t>(filter));
        } else if (filter < 0) {
            a.kind = Action::Kind::Filter;
            size_t t = l.type_base + static_cast<uint64_t>(-filter - 1);
            for (int k = 0; k < 1000 && !s.bad; k++) {
                uint64_t index = uleb(s, t);
                if (!index)
                    break;
                a.types.push_back(type_entry(l, index));
            }
        }
        if (!next)
            break;
        q = static_cast<size_t>(static_cast<int64_t>(next_at) + next);
    }
}

/* the handlers of the LSDA at section+offset of a function: `catch T`, `catch ...`, `filter(T, ...)` */
void lsda_clauses(const Object &o, int section, uint64_t offset,
                  int function_section, uint64_t function,
                  common::vector<char *> *out)
{
    const Section &sec = o.sections[section];
    Lsda l;
    l.object = &o;
    l.section = section;
    l.bytes = section_bytes(o, sec);
    Bytes &s = l.bytes;
    size_t p = offset;
    unsigned lpstart = s.at(p++);
    encoded(s, p, lpstart);
    l.type_encoding = s.at(p++);
    if (l.type_encoding != 0xff) {
        uint64_t skip = uleb(s, p);
        l.type_base = p + skip;
    }
    unsigned call_site_encoding = s.at(p++);
    uint64_t length = uleb(s, p);
    size_t table_end = p + length;
    while (p < table_end && !s.bad) {
        encoded(s, p, call_site_encoding);
        encoded(s, p, call_site_encoding);
        int64_t pad = encoded(s, p, call_site_encoding);
        uint64_t action = uleb(s, p);
        if (!pad || !action)
            continue;
        common::vector<Action> chain;
        chain_read(l, table_end, action, &chain);
        bool only_catch_all = std::ssize(chain) == 1 &&
                              chain[0].kind == Action::Kind::Catch &&
                              !chain[0].type;
        if (only_catch_all && terminates(o, function_section, function,
                                         static_cast<uint64_t>(pad)))
            continue;
        for (int i = 0; i < std::ssize(chain); i++) {
            Action &a = chain[i];
            if (a.kind == Action::Kind::Filter)
                filter_clause(a, out);
            if (a.kind != Action::Kind::Catch)
                continue;
            if (a.type)
                out->push_back(text_format("catch %s", a.type));
            else
                out->push_back(text_dup("catch ..."));
        }
    }
}

struct Function {
    char *name = nullptr;
    common::vector<char *> clauses;
};

struct Cie {
    uint64_t at = 0;
    unsigned lsda = 0xff;
    unsigned pointer = 0;
};

const Cie *cie_find(const common::vector<Cie> &cies, uint64_t at)
{
    for (int i = 0; i < std::ssize(cies); i++) {
        if (cies[i].at == at)
            return &cies[i];
    }
    return nullptr;
}

/* one CIE record's augmentation: the 'L' (LSDA) and 'R' (FDE pointer) encodings */
Cie cie_read(Bytes &s, size_t start)
{
    Cie c;
    c.at = start - 4;
    size_t q = start + 5;
    size_t aug = q;
    while (s.at(q))
        q++;
    size_t aug_end = q;
    q++;
    uleb(s, q);
    sleb(s, q);
    uleb(s, q);
    if (s.at(aug) == 'z') {
        uleb(s, q);
        for (size_t k = aug + 1; k < aug_end; k++) {
            unsigned ch = s.at(k);
            if (ch == 'P') {
                unsigned enc = s.at(q);
                q += 1 + encoded_size(enc);
            } else if (ch == 'L') {
                c.lsda = s.at(q++);
            } else if (ch == 'R') {
                c.pointer = s.at(q++);
            }
        }
    }
    return c;
}

void function_set(common::vector<Function> *out, char *name,
                  common::vector<char *> &clauses)
{
    qsort(clauses.data(), clauses.size(), sizeof(char *), compare_text);
    Function *f = nullptr;
    for (int i = 0; i < std::ssize(*out) && !f; i++) {
        if (!strcmp((*out)[i].name, name))
            f = &(*out)[i];
    }
    if (!f) {
        f = &out->emplace_back();
        f->name = name;
    }
    f->clauses.clear();
    for (int i = 0; i < std::ssize(clauses); i++) {
        if (!i || strcmp(clauses[i], clauses[i - 1]))
            f->clauses.push_back(clauses[i]);
    }
}

/* every function that has an LSDA: its FDE (in .eh_frame, whose CIE has an 'L' augmentation) points, by
   relocations, at the function and at its table */
void functions_read(const Object &o, common::vector<Function> *out)
{
    for (int i = 0; i < std::ssize(o.sections); i++) {
        const Section &sec = o.sections[i];
        if (strcmp(sec.name, ".eh_frame"))
            continue;
        Bytes s = section_bytes(o, sec);
        common::vector<Cie> cies;
        size_t p = 0;
        while (p + 4 <= s.size && !s.bad) {
            auto length = load_at<uint32_t>(o.bytes + sec.offset, p);
            if (!length)
                break;
            size_t start = p + 4;
            size_t end = start + length;
            if (end > s.size)
                break;
            auto cie_id = load_at<uint32_t>(o.bytes + sec.offset, start);
            if (cie_id == 0) {
                cies.push_back(cie_read(s, start));
            } else {
                const Cie *cie = cie_find(cies, start - cie_id);
                if (cie && cie->lsda != 0xff) {
                    size_t q = start + 4;
                    Target pc = target_of(o, i, q);
                    q += 2 * encoded_size(cie->pointer);
                    uleb(s, q);
                    Target lsda = target_of(o, i, q);
                    bool places = pc.kind == Target::Kind::Place &&
                                  lsda.kind == Target::Kind::Place;
                    if (places) {
                        common::vector<char *> clauses;
                        lsda_clauses(o, lsda.section, lsda.offset, pc.section,
                                     pc.offset, &clauses);
                        function_set(out, function_at(o, pc.section, pc.offset),
                                     clauses);
                    }
                }
            }
            p = end;
        }
    }
}

int function_order(const void *a, const void *b)
{
    return strcmp(static_cast<const Function *>(a)->name,
                  static_cast<const Function *>(b)->name);
}

/* `FUNCTION: clause, clause` for each function with a handler, by name; null when the object does not read */
char *lsda_text(const char *path)
{
    Object o;
    if (!object_read(path, &o))
        return nullptr;
    common::vector<Function> functions;
    functions_read(o, &functions);
    qsort(functions.data(), functions.size(), sizeof(Function), function_order);
    char *text = text_dup("");
    for (int i = 0; i < std::ssize(functions); i++) {
        const Function &f = functions[i];
        if (f.clauses.empty())
            continue;
        char *line = text_format("%s: ", f.name);
        for (int k = 0; k < std::ssize(f.clauses); k++) {
            const char *separator = ", ";
            if (!k)
                separator = "";
            line = text_format("%s%s%s", line, separator, f.clauses[k]);
        }
        text = text_format("%s%s\n", text, line);
    }
    free(o.bytes);
    return text;
}

/* `// NAME: TEXT` lines of a source, TEXT of each */
void lines_after(const char *source, const char *name,
                 common::vector<char *> *out)
{
    char *prefix = text_format("// %s:", name);
    size_t k = strlen(prefix);
    for (const char *at = source; at && *at;) {
        const char *end = strchr(at, '\n');
        if (!strncmp(at, prefix, k)) {
            const char *from = at + k;
            while (*from == ' ')
                from++;
            size_t n = strlen(from);
            if (end)
                n = static_cast<size_t>(end - from);
            out->push_back(text_format("%.*s", static_cast<int>(n), from));
        }
        if (!end)
            break;
        at = end + 1;
    }
    free(prefix);
}

/* the text of the first `// NAME: TEXT` line, or null */
char *line_after(const char *source, const char *name)
{
    common::vector<char *> found;
    lines_after(source, name, &found);
    if (found.empty())
        return nullptr;
    return found[0];
}

struct Run {
    char *directory = nullptr; /* src/test/eh */
    const Host *host = nullptr;
    const Options *options = nullptr;
};

Run run;

/* the flags both compiles share: the target's, the runtime's headers, exceptions on */
void flags_common(common::vector<char *> *flags)
{
    const Host &h = *run.host;
    flags->push_back(text_format("--target=%s", h.triple));
    flags->push_back(text_dup("-nostdinc"));
    flags->push_back(text_dup("-I"));
    flags->push_back(text_format("%s/src/test/rt/include", h.source_root));
    flags->push_back(text_dup("-isystem"));
    flags->push_back(text_format("%s/freestanding", h.headers));
    flags->push_back(text_dup("-fno-PIE"));
    flags->push_back(text_dup("-x"));
    flags->push_back(text_dup("c++"));
    flags->push_back(text_dup("-w"));
    flags->push_back(text_dup("-fexceptions"));
}

/* -fvir-report names each function the front end built directly (`// eh-prebuilt: SYMBOL`) or declined
   (`// eh-refused: NAME`); the report goes to the process's standard error, so this runs in a child */
char *judge_markers(const char *path, const char *source, const char *stem)
{
    common::vector<char *> built;
    lines_after(source, "eh-prebuilt", &built);
    common::vector<char *> refused;
    lines_after(source, "eh-refused", &refused);
    if (built.empty() && refused.empty())
        return nullptr;
    common::vector<char *> args;
    flags_common(&args);
    args.push_back(text_dup("-std=c++20"));
    char *std = line_after(source, "eh-std");
    if (std)
        args.push_back(std);
    args.push_back(text_dup(run.options->level));
    char *vflags = line_after(source, "eh-vflags");
    for (char *w = vflags; w && *w;) {
        char *end = w + strcspn(w, " \t\n");
        if (*end)
            *end++ = 0;
        if (*w)
            args.push_back(w);
        w = end;
    }
    for (int v = 0; v < std::ssize(run.options->vflags); v++)
        args.push_back(run.options->vflags[v]);
    args.push_back(text_dup("-fvir-report"));
    args.push_back(text_dup("-c"));
    args.push_back(text_dup(path));
    args.push_back(text_dup("-o"));
    args.push_back(
        text_format("%s/%s.report.o", run.options->out_directory, stem));
    Capture streams;
    capture_begin(&streams);
    char *err = nullptr;
    int status = compile_capture(run.host->source_root, args.data(),
                                 static_cast<int>(args.size()), &err);
    char *unused = nullptr;
    char *report = nullptr;
    size_t unused_length = 0, report_length = 0;
    capture_end(&streams, &unused, &unused_length, &report, &report_length);
    if (status)
        return text_format("vcc: exit %d: %s", status, err);
    char *all = text_format("%s%s", text_or_empty(err), text_or_empty(report));
    for (int k = 0; k < std::ssize(built); k++) {
        char *needle = text_format("vir: %s: prebuilt", built[k]);
        if (!strstr(all, needle))
            return text_format("no \"%s\" in -fvir-report", needle);
    }
    for (int k = 0; k < std::ssize(refused); k++) {
        char *needle = text_format("vir: %s: not prebuilt", refused[k]);
        if (!strstr(all, needle))
            return text_format("no \"%s\" in -fvir-report", needle);
    }
    return nullptr;
}

/* the first line of two texts that differs, for the message */
char *first_difference(const char *want, const char *got)
{
    return text_format(
        "handlers differ\n--- clang++ (NAME.lsda)\n%s--- vcc\n%s", want, got);
}

char *judge_lsda(void *, const Instance &instance)
{
    const char *name = instance.test;
    char *path = text_format("%s/%s", run.directory, name);
    size_t length = 0;
    char *source = file_text(path, &length);
    if (!source)
        return text_format("cannot read %s", path);
    char *stem = text_dup(name);
    stem[strlen(stem) - 4] = 0;
    char *why = judge_markers(path, source, stem);
    if (why)
        return why;
    common::vector<char *> args;
    flags_common(&args);
    char *std = line_after(source, "eh-std");
    if (!std)
        std = text_dup("-std=c++20");
    args.push_back(std);
    args.push_back(text_dup("-O0"));
    args.push_back(text_dup("-c"));
    args.push_back(path);
    args.push_back(text_dup("-o"));
    char *object = text_format("%s/%s.o", run.options->out_directory, stem);
    args.push_back(object);
    char *err = nullptr;
    int status = compile_capture(run.host->source_root, args.data(),
                                 static_cast<int>(args.size()), &err);
    if (status)
        return text_format("vcc: exit %d: %s", status, err);
    char *got = lsda_text(object);
    if (!got)
        return text_dup("the object does not read as ELF64");
    char *expect_path = text_format("%s/%s.lsda", run.directory, stem);
    char *want = file_text(expect_path, &length);
    if (!want)
        return text_format("no %s (vtest --snapshot eh-lsda)", expect_path);
    if (strcmp(want, got))
        return first_difference(want, got);
    return nullptr;
}

int run_eh_lsda(const Host &h, const Options &o)
{
    if (!strcmp(
            h.os,
            "darwin")) { /* (T-darwin-vtest: the ELF .gcc_except_table of clang++'s object) */
        fprintf(stderr, "eh-lsda: needs a Linux host (ELF exception tables)\n");
        return 0;
    }
    run.directory = text_format("%s/src/test/eh", h.source_root);
    run.host = &h;
    run.options = &o;
    mkdir(o.out_directory, 0777);
    common::vector<char *> all;
    const std::array<const char *, 1> suffixes = {".cpp"};
    files_below(run.directory, suffixes.data(), 1, &all);
    Collector collector;
    for (int i = 0; i < std::ssize(all); i++) {
        if (!strncmp(all[i], "cxx_", 4))
            collector.test(all[i]);
    }
    return collector_run("eh-lsda", collector, judge_lsda, nullptr, o, true);
}

Suite eh_lsda_suite = {
    .name = "eh-lsda",
    .covers = "src/frontend/cplusplus src/test/eh src/test/rt/include",
    .about = "src/test/eh C++ tests: the exception tables' "
             "handlers per function = clang++'s "
             "(NAME.lsda), the -fvir-report markers",
    .run = run_eh_lsda};
SuiteRegistration eh_lsda_registration(&eh_lsda_suite);

} // namespace

/* `vtest --snapshot eh-lsda`: NAME.lsda of every cxx_NAME.cpp, from clang++ -O0 -fexceptions (run from the
   checkout) */
int eh_lsda_snapshot(const char *root)
{
    char *clang = tool_path("clang++");
    if (!clang) {
        fprintf(stderr, "vtest --snapshot eh-lsda: no clang++\n");
        return 1;
    }
    char *dir = text_format("%s/src/test/eh", root);
    char *scratch = text_format("%s/build/eh-lsda-snapshot", root);
    if (!port::tree_make(scratch))
        return 1;
    char **names = nullptr;
    int n = directory_names(dir, ".cpp", &names);
    int failed = 0;
    for (int i = 0; i < n; i++) {
        if (strncmp(names[i], "cxx_", 4))
            continue;
        char *stem = text_dup(names[i]);
        stem[strlen(stem) - 4] = 0;
        char *path = text_format("%s/%s", dir, names[i]);
        size_t length = 0;
        char *source = file_text(path, &length);
        char *std = line_after(source, "eh-std");
        if (!std)
            std = text_dup("-std=c++20");
        char *object = text_format("%s/%s.o", scratch, stem);
        char *command =
            text_format("'%s' -O0 %s -fexceptions -w -c '%s' -o '%s'", clang,
                        std, path, object);
        char *text = nullptr;
        if (!system(command))
            text = lsda_text(object);
        if (!text) {
            fprintf(stderr, "vtest --snapshot eh-lsda: %s: clang++ failed\n",
                    stem);
            failed++;
            continue;
        }
        char *out_path = text_format("%s/%s.lsda", dir, stem);
        FILE *f = fopen(out_path, "w");
        if (!f)
            return 1;
        fputs(text, f);
        fclose(f);
    }
    return failed != 0;
}

} // namespace vtest_suite
