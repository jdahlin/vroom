/*
 * ELF64 relocatable objects checked in this process, in place of llvm-dwarfdump and llvm-nm (the dwarf and cfi
 * suites): the structure of .debug_abbrev, .debug_info and .debug_line (DWARF 4 and 5, DWARF32), and the
 * frames of .eh_frame (one FDE per sized function, the CFA program run to its last row).  The sections'
 * relocations are applied to a copy first (an object has zeros where a linked image has addresses and
 * offsets).  A reader that fails records why in `detail`; it never reads outside the object.
 */
#include "suite.h"
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

thread_local void (*dwarf_feature_hook)(uint64_t key) = nullptr;

namespace
{

constexpr uint64_t ShfExecinstr = 4;
constexpr uint16_t MachineAarch64 = 183, MachineX86_64 = 62;
constexpr uint32_t RelAarch64Abs64 = 257, RelAarch64Abs32 = 258,
                   RelX86_64_64 = 1, RelX86_64_32 = 10, RelX86_64_32S = 11,
                   RelX86_64_Dtpoff64 = 17, RelX86_64_Dtpoff32 = 21;

struct Object {
    char *file = nullptr;
    size_t length = 0;
    Elf64_Ehdr header = {};
    common::vector<Elf64_Shdr> sections;
    common::vector<Elf64_Sym> symbols;
    const Elf64_Shdr *names = nullptr;

    const char *section_name(int i) const
    {
        return file + names->sh_offset + sections[i].sh_name;
    }
    int find(const char *name) const
    {
        for (int i = 0; i < std::ssize(sections); i++)
            if (!strcmp(section_name(i), name))
                return i;
        return -1;
    }
};

bool object_open(const char *path, Object *o, char **detail)
{
    o->file = file_text(path, &o->length);
    if (!o->file || o->length < sizeof o->header ||
        memcmp(o->file, ELFMAG, SELFMAG)) {
        *detail = text_format("%s: not an ELF64 object", path);
        return false;
    }
    memcpy(&o->header, o->file, sizeof o->header);
    if (o->header.e_shentsize != sizeof(Elf64_Shdr) ||
        o->header.e_shoff > o->length ||
        o->length - o->header.e_shoff <
            static_cast<uint64_t>(o->header.e_shnum) * sizeof(Elf64_Shdr) ||
        o->header.e_shstrndx >= o->header.e_shnum) {
        *detail = text_dup("the section header table is outside the file");
        return false;
    }
    for (int i = 0; i < o->header.e_shnum; i++) {
        Elf64_Shdr s;
        memcpy(&s,
               o->file + o->header.e_shoff +
                   static_cast<uint64_t>(i) * sizeof s,
               sizeof s);
        if (s.sh_type != SHT_NOBITS &&
            (s.sh_offset > o->length || s.sh_size > o->length - s.sh_offset)) {
            *detail = text_format("section %d is outside the file", i);
            return false;
        }
        o->sections.push_back(s);
    }
    o->names = &o->sections[o->header.e_shstrndx];
    for (int i = 0; i < std::ssize(o->sections); i++) {
        if (o->sections[i].sh_type != SHT_SYMTAB)
            continue;
        for (uint64_t k = 0; k < o->sections[i].sh_size / sizeof(Elf64_Sym);
             k++)
            memcpy(&o->symbols.emplace_back(),
                   o->file + o->sections[i].sh_offset + k * sizeof(Elf64_Sym),
                   sizeof(Elf64_Sym));
    }
    return true;
}

/* a section's bytes with its relocations applied (S + A for the absolute types); malloc'ed */
uint8_t *section_relocated(const Object &o, int index, char **detail)
{
    const Elf64_Shdr &s = o.sections[index];
    auto *bytes = static_cast<uint8_t *>(malloc(s.sh_size + 8));
    memcpy(bytes, o.file + s.sh_offset, s.sh_size);
    for (int r = 0; r < std::ssize(o.sections); r++) {
        const Elf64_Shdr &rs = o.sections[r];
        if (rs.sh_type != SHT_RELA ||
            rs.sh_info != static_cast<uint32_t>(index))
            continue;
        for (uint64_t k = 0; k < rs.sh_size / sizeof(Elf64_Rela); k++) {
            Elf64_Rela rel;
            memcpy(&rel, o.file + rs.sh_offset + k * sizeof rel, sizeof rel);
            uint32_t type = ELF64_R_TYPE(rel.r_info);
            uint64_t sym = rel.r_info >> 32;
            if (sym >=
                static_cast<uint64_t>(static_cast<int>(o.symbols.size()))) {
                *detail = text_format("%s: relocation %llu names symbol %llu",
                                      o.section_name(index),
                                      static_cast<unsigned long long>(k),
                                      static_cast<unsigned long long>(sym));
                free(bytes);
                return nullptr;
            }
            uint64_t value = o.symbols[static_cast<int>(sym)].st_value +
                             static_cast<uint64_t>(rel.r_addend);
            size_t width = 0;
            if (o.header.e_machine == MachineAarch64) {
                if (type == RelAarch64Abs64)
                    width = 8;
                else if (type == RelAarch64Abs32)
                    width = 4;
            } else if (o.header.e_machine == MachineX86_64) {
                if (type == RelX86_64_64 || type == RelX86_64_Dtpoff64)
                    width = 8;
                else if (type == RelX86_64_32 || type == RelX86_64_32S ||
                         type == RelX86_64_Dtpoff32)
                    width = 4;
            }
            if (!width || rel.r_offset > s.sh_size ||
                width > s.sh_size - rel.r_offset) {
                *detail =
                    text_format("%s: relocation type %u at %#llx is not one a "
                                "debug section has",
                                o.section_name(index), type,
                                static_cast<unsigned long long>(rel.r_offset));
                free(bytes);
                return nullptr;
            }
            memcpy(bytes + rel.r_offset, &value,
                   width); /* (little-endian hosts and targets) */
        }
    }
    return bytes;
}

struct Reader {
    const uint8_t *p, *end;
    bool bad = false;

    Reader(const uint8_t *begin, const uint8_t *limit) : p(begin), end(limit)
    {
    }
    bool has(uint64_t n) const
    {
        return static_cast<uint64_t>(end - p) >= n;
    }
    uint64_t unsigned_n(int n)
    {
        if (!has(static_cast<uint64_t>(n))) {
            bad = true;
            p = end;
            return 0;
        }
        uint64_t v = 0;
        for (int i = 0; i < n; i++)
            v |= static_cast<uint64_t>(p[i]) << (8 * i);
        p += n;
        return v;
    }
    uint64_t u8()
    {
        return unsigned_n(1);
    }
    uint64_t u16()
    {
        return unsigned_n(2);
    }
    uint64_t u32()
    {
        return unsigned_n(4);
    }
    uint64_t u64()
    {
        return unsigned_n(8);
    }
    uint64_t uleb()
    {
        uint64_t v = 0;
        for (int shift = 0;; shift += 7) {
            if (p >= end || shift > 63) {
                bad = true;
                return 0;
            }
            uint8_t b = *p++;
            v |= static_cast<uint64_t>(b & 0x7f) << shift;
            if (!(b & 0x80))
                return v;
        }
    }
    int64_t sleb()
    {
        int64_t v = 0;
        int shift = 0;
        for (;;) {
            if (p >= end || shift > 63) {
                bad = true;
                return 0;
            }
            uint8_t b = *p++;
            v |= static_cast<int64_t>(b & 0x7f) << shift;
            shift += 7;
            if (!(b & 0x80)) {
                if (shift < 64 && (b & 0x40))
                    v |= -(static_cast<int64_t>(1) << shift);
                return v;
            }
        }
    }
    void skip(uint64_t n)
    {
        if (!has(n)) {
            bad = true;
            p = end;
            return;
        }
        p += n;
    }
    void skip_string()
    {
        while (p < end && *p)
            p++;
        if (p >= end) {
            bad = true;
            return;
        }
        p++;
    }
};

constexpr uint32_t FormAddr = 0x01;
constexpr uint32_t FormBlock2 = 0x03;
constexpr uint32_t FormBlock4 = 0x04;
constexpr uint32_t FormData2 = 0x05;
constexpr uint32_t FormData4 = 0x06;
constexpr uint32_t FormData8 = 0x07;
constexpr uint32_t FormString = 0x08;
constexpr uint32_t FormBlock = 0x09;
constexpr uint32_t FormBlock1 = 0x0a;
constexpr uint32_t FormData1 = 0x0b;
constexpr uint32_t FormFlag = 0x0c;
constexpr uint32_t FormSdata = 0x0d;
constexpr uint32_t FormStrp = 0x0e;
constexpr uint32_t FormUdata = 0x0f;
constexpr uint32_t FormRefAddr = 0x10;
constexpr uint32_t FormRef1 = 0x11;
constexpr uint32_t FormRef2 = 0x12;
constexpr uint32_t FormRef4 = 0x13;
constexpr uint32_t FormRef8 = 0x14;
constexpr uint32_t FormRefUdata = 0x15;
constexpr uint32_t FormIndirect = 0x16;
constexpr uint32_t FormSecOffset = 0x17;
constexpr uint32_t FormExprloc = 0x18;
constexpr uint32_t FormFlagPresent = 0x19;
constexpr uint32_t FormStrx = 0x1a;
constexpr uint32_t FormAddrx = 0x1b;
constexpr uint32_t FormRefSup4 = 0x1c;
constexpr uint32_t FormStrpSup = 0x1d;
constexpr uint32_t FormData16 = 0x1e;
constexpr uint32_t FormLineStrp = 0x1f;
constexpr uint32_t FormRefSig8 = 0x20;
constexpr uint32_t FormImplicitConst = 0x21;
constexpr uint32_t FormLoclistx = 0x22;
constexpr uint32_t FormRnglistx = 0x23;
constexpr uint32_t FormRefSup8 = 0x24;
constexpr uint32_t FormStrx1 = 0x25;
constexpr uint32_t FormStrx2 = 0x26;
constexpr uint32_t FormStrx3 = 0x27;
constexpr uint32_t FormStrx4 = 0x28;
constexpr uint32_t FormAddrx1 = 0x29;
constexpr uint32_t FormAddrx2 = 0x2a;
constexpr uint32_t FormAddrx3 = 0x2b;
constexpr uint32_t FormAddrx4 = 0x2c;
constexpr uint32_t AtLowPc = 0x11;
constexpr uint32_t AtHighPc = 0x12;
constexpr uint32_t AtStmtList = 0x10;

struct Attribute {
    uint32_t name, form;
    int64_t implicit;
};
struct Abbreviation {
    uint64_t code{};
    uint32_t tag{};
    bool children{};
    common::vector<Attribute> attributes;
};

struct DwarfSections {
    const uint8_t *abbrev = nullptr, *info = nullptr, *line = nullptr,
                  *str = nullptr, *line_str = nullptr;
    size_t abbrev_size = 0, info_size = 0, line_size = 0, str_size = 0,
           line_str_size = 0;
    uint64_t text_size =
        0; /* the largest executable section: what an address range must fit in */
};

/* the abbreviations of the table at offset */
bool abbreviations_read(const DwarfSections &d, uint64_t offset,
                        common::vector<Abbreviation> *out, char **detail)
{
    if (offset >= d.abbrev_size) {
        *detail =
            text_format(".debug_abbrev offset %#llx is outside the section",
                        static_cast<unsigned long long>(offset));
        return false;
    }
    Reader r(d.abbrev + offset, d.abbrev + d.abbrev_size);
    for (;;) {
        uint64_t code = r.uleb();
        if (r.bad) {
            *detail = text_dup(".debug_abbrev ends inside an entry");
            return false;
        }
        if (!code)
            return true;
        Abbreviation &a = out->emplace_back();
        a.code = code;
        a.tag = static_cast<uint32_t>(r.uleb());
        uint64_t children = r.u8();
        if (children > 1) {
            *detail = text_format("abbreviation %llu: children flag %llu",
                                  static_cast<unsigned long long>(code),
                                  static_cast<unsigned long long>(children));
            return false;
        }
        a.children = children == 1;
        if (dwarf_feature_hook)
            dwarf_feature_hook(1ULL << 56 | static_cast<uint64_t>(a.tag) << 8 |
                               children);
        for (;;) {
            Attribute at = {};
            at.name = static_cast<uint32_t>(r.uleb());
            at.form = static_cast<uint32_t>(r.uleb());
            if (at.form == FormImplicitConst)
                at.implicit = r.sleb();
            if (r.bad) {
                *detail = text_dup(".debug_abbrev ends inside an entry");
                return false;
            }
            if (!at.name && !at.form)
                break;
            if (dwarf_feature_hook)
                dwarf_feature_hook(
                    2ULL << 56 | static_cast<uint64_t>(a.tag) << 32 |
                    static_cast<uint64_t>(at.name) << 16 | at.form);
            a.attributes.push_back(at);
        }
        for (int i = 0; i + 1 < std::ssize(*out); i++)
            if ((*out)[i].code == code) {
                *detail = text_format("abbreviation code %llu is defined twice",
                                      static_cast<unsigned long long>(code));
                return false;
            }
    }
}

/* one attribute value of the form: its size consumed, and for the forms a check needs, the value */
bool form_read(Reader *r, uint32_t form, int address_size, int version,
               int64_t implicit, uint64_t *value, bool *is_reference)
{
    *value = 0;
    *is_reference = false;
    switch (form) {
    case FormAddr:
        *value = r->unsigned_n(address_size);
        break;
    case FormData1:
    case FormFlag:
    case FormStrx1:
    case FormAddrx1:
        *value = r->u8();
        break;
    case FormRef1:
        *value = r->u8();
        *is_reference = true;
        break;
    case FormData2:
    case FormStrx2:
    case FormAddrx2:
        *value = r->u16();
        break;
    case FormRef2:
        *value = r->u16();
        *is_reference = true;
        break;
    case FormStrx3:
    case FormAddrx3:
        *value = r->unsigned_n(3);
        break;
    case FormData4:
    case FormStrx4:
    case FormAddrx4:
    case FormRefSup4:
        *value = r->u32();
        break;
    case FormRef4:
        *value = r->u32();
        *is_reference = true;
        break;
    case FormData8:
    case FormRefSig8:
    case FormRefSup8:
        *value = r->u64();
        break;
    case FormRef8:
        *value = r->u64();
        *is_reference = true;
        break;
    case FormData16:
        r->skip(16);
        break;
    case FormSdata:
        *value = static_cast<uint64_t>(r->sleb());
        break;
    case FormUdata:
    case FormStrx:
    case FormAddrx:
    case FormLoclistx:
    case FormRnglistx:
        *value = r->uleb();
        break;
    case FormRefUdata:
        *value = r->uleb();
        *is_reference = true;
        break;
    case FormString:
        r->skip_string();
        break;
    case FormStrp:
    case FormLineStrp:
    case FormSecOffset:
    case FormStrpSup:
    case FormRefAddr:
        *value = r->u32();
        (void)version;
        break;
    case FormBlock1:
        r->skip(r->u8());
        break;
    case FormBlock2:
        r->skip(r->u16());
        break;
    case FormBlock4:
        r->skip(r->u32());
        break;
    case FormBlock:
    case FormExprloc:
        r->skip(r->uleb());
        break;
    case FormFlagPresent:
        break;
    case FormImplicitConst:
        *value = static_cast<uint64_t>(implicit);
        break;
    default:
        return false;
    }
    return !r->bad;
}

bool info_verify(const DwarfSections &d, char **detail)
{
    Reader r(d.info, d.info + d.info_size);
    while (r.p < r.end) {
        auto unit = static_cast<uint64_t>(r.p - d.info);
        uint64_t length = r.u32();
        if (length == 0xffffffffu || r.bad || !r.has(length)) {
            *detail = text_format(".debug_info unit at %#llx: length %#llx is "
                                  "not DWARF32 or leaves the section",
                                  static_cast<unsigned long long>(unit),
                                  static_cast<unsigned long long>(length));
            return false;
        }
        Reader u(r.p, r.p + length);
        r.p += length;
        uint64_t version = u.u16(), address_size = 0, abbrev_offset = 0;
        if (version == 5) {
            uint64_t type = u.u8();
            address_size = u.u8();
            abbrev_offset = u.u32();
            if (type != 1 &&
                type !=
                    3) { /* DW_UT_compile, DW_UT_type: what a C compiler writes */
                if (type != 2 && type != 4 && type != 5 && type != 6) {
                    *detail =
                        text_format("unit at %#llx: unit type %llu",
                                    static_cast<unsigned long long>(unit),
                                    static_cast<unsigned long long>(type));
                    return false;
                }
            }
        } else if (version == 4 || version == 3 || version == 2) {
            abbrev_offset = u.u32();
            address_size = u.u8();
        } else {
            *detail = text_format("unit at %#llx: version %llu",
                                  static_cast<unsigned long long>(unit),
                                  static_cast<unsigned long long>(version));
            return false;
        }
        if (u.bad || (address_size != 4 && address_size != 8)) {
            *detail =
                text_format("unit at %#llx: address size %llu",
                            static_cast<unsigned long long>(unit),
                            static_cast<unsigned long long>(address_size));
            return false;
        }
        common::vector<Abbreviation> abbreviations;
        if (!abbreviations_read(d, abbrev_offset, &abbreviations, detail))
            return false;
        common::vector<uint64_t> die_offsets, references;
        uint64_t unit_start = unit, depth = 0;
        uint64_t low_pc = 0;
        bool have_low = false;
        bool covers_nothing = false; /* the unit itself: a range of no bytes */
        while (u.p < u.end) {
            auto die = static_cast<uint64_t>(u.p - d.info);
            uint64_t code = u.uleb();
            if (u.bad) {
                *detail = text_format("DIE at %#llx: truncated",
                                      static_cast<unsigned long long>(die));
                return false;
            }
            if (!code) {
                if (!depth) {
                    *detail = text_format(
                        "DIE at %#llx: a null entry at the top level",
                        static_cast<unsigned long long>(die));
                    return false;
                }
                depth--;
                if (!depth)
                    break;
                continue;
            }
            die_offsets.push_back(die);
            const Abbreviation *a = nullptr;
            for (int i = 0; i < std::ssize(abbreviations); i++)
                if (abbreviations[i].code == code)
                    a = &abbreviations[i];
            if (!a) {
                *detail = text_format(
                    "DIE at %#llx: abbreviation code %llu is not in the table",
                    static_cast<unsigned long long>(die),
                    static_cast<unsigned long long>(code));
                return false;
            }
            for (int k = 0; k < std::ssize(a->attributes); k++) {
                const Attribute &at = a->attributes[k];
                uint32_t form = at.form;
                uint64_t value = 0;
                bool reference = false;
                if (form == FormIndirect)
                    form = static_cast<uint32_t>(u.uleb());
                if (!form_read(&u, form, static_cast<int>(address_size),
                               static_cast<int>(version), at.implicit, &value,
                               &reference)) {
                    *detail = text_format("DIE at %#llx: attribute %#x has a "
                                          "form (%#x) that does not decode",
                                          static_cast<unsigned long long>(die),
                                          at.name, form);
                    return false;
                }
                if (reference) {
                    if (form != FormRefAddr)
                        value += unit_start;
                    references.push_back(value);
                }
                if (form == FormRefAddr)
                    references.push_back(value);
                if ((form == FormStrp && value >= d.str_size) ||
                    (form == FormLineStrp && value >= d.line_str_size)) {
                    *detail =
                        text_format("DIE at %#llx: string offset %#llx is "
                                    "outside its section",
                                    static_cast<unsigned long long>(die),
                                    static_cast<unsigned long long>(value));
                    return false;
                }
                if (at.name == AtStmtList && form == FormSecOffset &&
                    value >= d.line_size) {
                    *detail =
                        text_format("DIE at %#llx: DW_AT_stmt_list %#llx is "
                                    "outside .debug_line",
                                    static_cast<unsigned long long>(die),
                                    static_cast<unsigned long long>(value));
                    return false;
                }
                if (at.name == AtLowPc && form == FormAddr) {
                    low_pc = value;
                    have_low = true;
                }
                if (at.name == AtHighPc && form != FormAddr) {
                    if (die_offsets.size() == 1)
                        covers_nothing = !value;
                    else if (covers_nothing && value) {
                        *detail = text_format(
                            "DIE at %#llx: it has code, and its unit's range "
                            "has none (a debugger finds no line of it)",
                            static_cast<unsigned long long>(die));
                        return false;
                    }
                }
                if (at.name == AtHighPc && form != FormAddr && have_low &&
                    d.text_size && low_pc + value > d.text_size) {
                    *detail = text_format(
                        "DIE at %#llx: the code range %#llx + %#llx leaves the "
                        "text section (%#llx)",
                        static_cast<unsigned long long>(die),
                        static_cast<unsigned long long>(low_pc),
                        static_cast<unsigned long long>(value),
                        static_cast<unsigned long long>(d.text_size));
                    return false;
                }
            }
            if (a->children)
                depth++;
            else if (!depth)
                break; /* (a unit of one childless DIE) */
        }
        if (depth || u.bad) {
            *detail = text_format("unit at %#llx: the DIE tree is not closed",
                                  static_cast<unsigned long long>(unit));
            return false;
        }
        for (int i = 0; i < std::ssize(references); i++) {
            bool found = false;
            for (int k = 0; k < std::ssize(die_offsets) && !found; k++)
                found = die_offsets[k] == references[i];
            if (!found) {
                *detail =
                    text_format("unit at %#llx: a reference to %#llx is no DIE",
                                static_cast<unsigned long long>(unit),
                                static_cast<unsigned long long>(references[i]));
                return false;
            }
        }
    }
    return true;
}

/* the entry-format lists of a DWARF 5 line header: count of entries, each read and its form skipped */
bool line_entries_skip(Reader *h, const DwarfSections &d, uint64_t *count_out)
{
    uint64_t format_count = h->u8();
    common::vector<uint64_t> forms;
    for (uint64_t i = 0; i < format_count; i++) {
        h->uleb();
        forms.push_back(h->uleb());
    }
    uint64_t count = h->uleb();
    for (uint64_t e = 0; e < count && !h->bad; e++)
        for (int i = 0; i < std::ssize(forms); i++) {
            uint64_t value = 0;
            bool reference = false;
            if (!form_read(h, static_cast<uint32_t>(forms[i]), 8, 5, 0, &value,
                           &reference))
                return false;
            if ((forms[i] == FormLineStrp && value >= d.line_str_size) ||
                (forms[i] == FormStrp && value >= d.str_size))
                return false;
        }
    *count_out = count;
    return !h->bad;
}

bool line_verify(const DwarfSections &d, char **detail)
{
    Reader r(d.line, d.line + d.line_size);
    while (r.p < r.end) {
        auto unit = static_cast<uint64_t>(r.p - d.line);
        uint64_t length = r.u32();
        if (length == 0xffffffffu || r.bad || !r.has(length)) {
            *detail = text_format(".debug_line unit at %#llx: length %#llx",
                                  static_cast<unsigned long long>(unit),
                                  static_cast<unsigned long long>(length));
            return false;
        }
        Reader u(r.p, r.p + length);
        r.p += length;
        uint64_t version = u.u16();
        if (version != 2 && version != 3 && version != 4 && version != 5) {
            *detail = text_format(".debug_line unit at %#llx: version %llu",
                                  static_cast<unsigned long long>(unit),
                                  static_cast<unsigned long long>(version));
            return false;
        }
        uint64_t address_size = 8;
        if (version == 5) {
            address_size = u.u8();
            u.u8(); /* segment selector size */
        }
        uint64_t header_length = u.u32();
        if (u.bad || !u.has(header_length)) {
            *detail =
                text_format(".debug_line unit at %#llx: header length %#llx",
                            static_cast<unsigned long long>(unit),
                            static_cast<unsigned long long>(header_length));
            return false;
        }
        const uint8_t *program = u.p + header_length;
        Reader h(u.p, program);
        uint64_t minimum = h.u8();
        if (version >= 4)
            h.u8(); /* maximum operations per instruction */
        h.u8();     /* default_is_stmt */
        int64_t line_base = static_cast<int8_t>(h.u8());
        uint64_t line_range = h.u8(), opcode_base = h.u8();
        if (h.bad || !minimum || !line_range || !opcode_base) {
            *detail = text_format(".debug_line unit at %#llx: header fields",
                                  static_cast<unsigned long long>(unit));
            return false;
        }
        std::array<uint8_t, 256> lengths = {};
        for (uint64_t i = 1; i < opcode_base; i++)
            lengths[i] = static_cast<uint8_t>(h.u8());
        uint64_t files = 0;
        if (version >= 5) {
            uint64_t directories = 0;
            if (!line_entries_skip(&h, d, &directories) ||
                !line_entries_skip(&h, d, &files)) {
                *detail = text_format(
                    ".debug_line unit at %#llx: the directory or file table",
                    static_cast<unsigned long long>(unit));
                return false;
            }
        } else {
            while (!h.bad && h.p < h.end && *h.p)
                h.skip_string();
            h.skip(1);
            while (!h.bad && h.p < h.end && *h.p) {
                h.skip_string();
                h.uleb();
                h.uleb();
                h.uleb();
                files++;
            }
            h.skip(1);
            files++; /* (files count from 1: index 0 is not one) */
        }
        if (h.bad || h.p != program) {
            *detail = text_format(".debug_line unit at %#llx: the header is "
                                  "%lld bytes off its length",
                                  static_cast<unsigned long long>(unit),
                                  static_cast<long long>(h.p - program));
            return false;
        }
        Reader p(program, u.end);
        uint64_t address = 0, previous = 0, file = 1, line = 1;
        bool ended = true, behind = false;
        while (p.p < p.end) {
            ended = false;
            uint64_t op = p.u8();
            if (dwarf_feature_hook) {
                uint64_t shown = op; /* (every special opcode is one feature) */
                if (op >= opcode_base)
                    shown = 255;
                dwarf_feature_hook(3ULL << 56 | shown);
            }
            if (op >= opcode_base) {
                uint64_t adjusted = op - opcode_base;
                address += (adjusted / line_range) * minimum;
                line = static_cast<uint64_t>(
                    static_cast<int64_t>(line) + line_base +
                    static_cast<int64_t>(adjusted % line_range));
                behind |= address < previous;
                previous = address;
            } else if (!op) {
                uint64_t size = p.uleb();
                if (p.bad || !size || !p.has(size)) {
                    *detail =
                        text_format(".debug_line unit at %#llx: an extended "
                                    "opcode of size %llu",
                                    static_cast<unsigned long long>(unit),
                                    static_cast<unsigned long long>(size));
                    return false;
                }
                const uint8_t *next = p.p + size;
                uint64_t sub = p.u8();
                if (dwarf_feature_hook)
                    dwarf_feature_hook(4ULL << 56 | sub);
                if (sub == 1) {
                    ended = true;
                    behind |= address < previous;
                    address = previous = 0;
                    file = 1;
                    line = 1;
                } else if (sub == 2) {
                    if (size - 1 != address_size) {
                        *detail = text_format(
                            ".debug_line unit at %#llx: DW_LNE_set_address of "
                            "%llu bytes",
                            static_cast<unsigned long long>(unit),
                            static_cast<unsigned long long>(size - 1));
                        return false;
                    }
                    address = p.unsigned_n(static_cast<int>(size - 1));
                }
                p.p = next;
            } else if (op == 1) {
                behind |= address < previous; /* DW_LNS_copy */
                previous = address;
            } else if (op == 2) {
                address += p.uleb() * minimum;
            } else if (op == 3) {
                line = static_cast<uint64_t>(static_cast<int64_t>(line) +
                                             p.sleb());
            } else if (op == 4) {
                file = p.uleb();
                uint64_t first_file = 1; /* (DWARF 5 numbers files from 0) */
                if (version >= 5)
                    first_file = 0;
                if (file >= files + first_file && files) {
                    *detail = text_format(
                        ".debug_line unit at %#llx: file %llu of %llu",
                        static_cast<unsigned long long>(unit),
                        static_cast<unsigned long long>(file),
                        static_cast<unsigned long long>(files));
                    return false;
                }
            } else if (op == 5 ||
                       op == 12) { /* set_column, set_discriminator */
                p.uleb();
            } else if (op == 6 || op == 7 || op == 10 || op == 11) {
                /* is_stmt, basic_block, prologue_end, epilogue_begin */
            } else if (op == 8) {
                address += ((255 - opcode_base) / line_range) * minimum;
            } else if (op == 9) {
                address += p.u16();
            } else {
                for (int i = 0; i < lengths[op]; i++)
                    p.uleb();
            }
            if (p.bad) {
                *detail = text_format(".debug_line unit at %#llx: the program "
                                      "ends inside an opcode",
                                      static_cast<unsigned long long>(unit));
                return false;
            }
            if (behind) {
                *detail = text_format(".debug_line unit at %#llx: an address "
                                      "goes backwards inside a sequence",
                                      static_cast<unsigned long long>(unit));
                return false;
            }
            if (static_cast<int64_t>(line) < 0) {
                *detail =
                    text_format(".debug_line unit at %#llx: a negative line",
                                static_cast<unsigned long long>(unit));
                return false;
            }
        }
        if (!ended) {
            *detail = text_format(".debug_line unit at %#llx: the program does "
                                  "not end with DW_LNE_end_sequence",
                                  static_cast<unsigned long long>(unit));
            return false;
        }
    }
    return true;
}

} // namespace

bool dwarf_object_check(const char *path, char **detail)
{
    Object o;
    if (!object_open(path, &o, detail))
        return false;
    DwarfSections d;
    std::array<uint8_t *, 5> copies = {};
    struct Want {
        const char *name;
        const uint8_t **bytes;
        size_t *size;
    };
    std::array<Want, 5> wanted = {
        Want{.name = ".debug_abbrev",
             .bytes = &d.abbrev,
             .size = &d.abbrev_size},
        Want{.name = ".debug_info", .bytes = &d.info, .size = &d.info_size},
        Want{.name = ".debug_line", .bytes = &d.line, .size = &d.line_size},
        Want{.name = ".debug_str", .bytes = &d.str, .size = &d.str_size},
        Want{.name = ".debug_line_str",
             .bytes = &d.line_str,
             .size = &d.line_str_size}};
    for (size_t i = 0; i < wanted.size(); i++) {
        int s = o.find(wanted[i].name);
        if (s < 0)
            continue;
        copies[i] = section_relocated(o, s, detail);
        if (!copies[i])
            return false;
        *wanted[i].bytes = copies[i];
        *wanted[i].size = o.sections[s].sh_size;
    }
    for (int i = 0; i < std::ssize(o.sections); i++)
        if ((o.sections[i].sh_flags & ShfExecinstr) &&
            o.sections[i].sh_size > d.text_size)
            d.text_size = o.sections[i].sh_size;
    if (!d.info || !d.abbrev || !d.line) {
        *detail = text_dup(
            "a -g object without .debug_info, .debug_abbrev or .debug_line");
        return false;
    }
    bool ok = info_verify(d, detail) && line_verify(d, detail);
    for (uint8_t *c : copies)
        free(c);
    return ok;
}

namespace
{

struct Frame {
    uint64_t cfa_register = 0;
    int64_t cfa_offset = 0;
    std::array<bool, 64> saved = {};
    std::array<int64_t, 64> offset = {};
};

struct Cie {
    uint64_t offset;
    uint64_t code_alignment;
    int64_t data_alignment;
    uint64_t return_register;
    uint8_t pointer_encoding;
    const uint8_t *initial, *initial_end;
};

/* runs a CFA program over frame; rows counts the advances that moved the location */
bool cfa_run(const uint8_t *p, const uint8_t *end, const Cie &cie,
             const Frame &initial, Frame *frame, int *rows, char **detail)
{
    Reader r(p, end);
    common::vector<Frame> stack;
    while (r.p < r.end) {
        auto op = static_cast<uint8_t>(r.u8());
        uint64_t reg = 0;
        if ((op & 0xc0) == 0x40) {
            if (op & 0x3f)
                (*rows)++;
            continue;
        }
        if ((op & 0xc0) == 0x80) {
            reg = op & 0x3f;
            int64_t off = static_cast<int64_t>(r.uleb()) * cie.data_alignment;
            if (reg < 64) {
                frame->saved[reg] = true;
                frame->offset[reg] = off;
            }
            continue;
        }
        if ((op & 0xc0) == 0xc0) {
            reg = op & 0x3f;
            if (reg < 64) {
                frame->saved[reg] = initial.saved[reg];
                frame->offset[reg] = initial.offset[reg];
            }
            continue;
        }
        switch (op) {
        case 0x00:
            break;
        case 0x02:
            if (r.u8())
                (*rows)++;
            break;
        case 0x03:
            if (r.u16())
                (*rows)++;
            break;
        case 0x04:
            if (r.u32())
                (*rows)++;
            break;
        case 0x05:
            reg = r.uleb();
            {
                int64_t off =
                    static_cast<int64_t>(r.uleb()) * cie.data_alignment;
                if (reg < 64) {
                    frame->saved[reg] = true;
                    frame->offset[reg] = off;
                }
            }
            break;
        case 0x06:
            reg = r.uleb();
            if (reg < 64) {
                frame->saved[reg] = initial.saved[reg];
                frame->offset[reg] = initial.offset[reg];
            }
            break;
        case 0x07:
        case 0x08:
            reg = r.uleb();
            if (reg < 64)
                frame->saved[reg] = false;
            break;
        case 0x09:
            r.uleb();
            r.uleb();
            break;
        case 0x0a:
            stack.push_back(*frame);
            break;
        case 0x0b:
            if (stack.empty()) {
                *detail =
                    text_dup("DW_CFA_restore_state with nothing remembered");
                return false;
            }
            *frame = stack.back();
            stack.pop_back();
            break;
        case 0x0c:
            frame->cfa_register = r.uleb();
            frame->cfa_offset = static_cast<int64_t>(r.uleb());
            break;
        case 0x0d:
            frame->cfa_register = r.uleb();
            break;
        case 0x0e:
            frame->cfa_offset = static_cast<int64_t>(r.uleb());
            break;
        case 0x0f:
            r.skip(r.uleb());
            break;
        case 0x10:
        case 0x16:
            r.uleb();
            r.skip(r.uleb());
            break;
        case 0x11:
        case 0x2f: {
            reg = r.uleb();
            int64_t off = r.sleb() * cie.data_alignment;
            if (op == 0x2f)
                off =
                    -static_cast<int64_t>(r.uleb()) * 0 -
                    off; /* (the negative form is unsigned: not written by vcc) */
            if (reg < 64) {
                frame->saved[reg] = true;
                frame->offset[reg] = off;
            }
            break;
        }
        case 0x12:
            frame->cfa_register = r.uleb();
            frame->cfa_offset = r.sleb() * cie.data_alignment;
            break;
        case 0x13:
            frame->cfa_offset = r.sleb() * cie.data_alignment;
            break;
        case 0x14:
            r.uleb();
            r.uleb();
            break;
        case 0x15:
            r.uleb();
            r.sleb();
            break;
        case 0x2d:
            break; /* DW_CFA_AARCH64_negate_ra_state */
        case 0x2e:
            r.uleb();
            break; /* DW_CFA_GNU_args_size */
        default:
            *detail = text_format("CFA opcode %#x is not one vcc writes", op);
            return false;
        }
        if (r.bad) {
            *detail = text_dup("a CFA program ends inside an instruction");
            return false;
        }
    }
    return true;
}

} // namespace

/* every function (a symbol with a size in an executable section) has one FDE of its size, the frames' programs
   decode, and a function with more than one row ends in the frame record's state: CFA = x29 + 16 with x29 and x30
   saved below it (aarch64; the register numbers are DWARF's) */
bool cfi_object_check(const char *path, char **detail)
{
    Object o;
    if (!object_open(path, &o, detail))
        return false;
    int eh = o.find(".eh_frame");
    if (eh < 0) {
        *detail = text_dup("no .eh_frame");
        return false;
    }
    struct Function {
        uint64_t address, size;
        bool seen;
    };
    common::vector<Function> functions;
    for (int i = 0; i < std::ssize(o.symbols); i++) {
        const Elf64_Sym &s = o.symbols[i];
        uint8_t type = ELF64_ST_TYPE(s.st_info);
        if (!s.st_size || type == STT_SECTION || type == STT_FILE ||
            !s.st_shndx || s.st_shndx >= std::ssize(o.sections) ||
            !(o.sections[s.st_shndx].sh_flags & ShfExecinstr))
            continue;
        bool alias = false;
        for (int k = 0; k < std::ssize(functions); k++)
            if (functions[k].address == s.st_value) {
                alias = true;
                functions[k].size = s.st_size;
            }
        if (!alias)
            functions.push_back(Function{
                .address = s.st_value, .size = s.st_size, .seen = false});
    }
    const Elf64_Shdr &section = o.sections[eh];
    const uint8_t *bytes =
        static_cast<const uint8_t *>(static_cast<const void *>(o.file)) +
        section.sh_offset;
    common::vector<Cie> cies;
    int fdes = 0;
    for (uint64_t offset = 0; offset + 4 <= section.sh_size;) {
        Reader r(bytes + offset, bytes + section.sh_size);
        uint64_t length = r.u32();
        if (!length)
            break;
        if (length == 0xffffffffu || !r.has(length) || length < 4) {
            *detail = text_format(".eh_frame record at %#llx has length %#llx",
                                  static_cast<unsigned long long>(offset),
                                  static_cast<unsigned long long>(length));
            return false;
        }
        const uint8_t *record_end = r.p + length;
        auto id_at = static_cast<uint64_t>(r.p - bytes);
        uint64_t id = r.u32();
        if (!id) {
            Cie c = {};
            c.offset = offset;
            uint64_t version = r.u8();
            if (version != 1 && version != 3) {
                *detail = text_format("CIE at %#llx: version %llu",
                                      static_cast<unsigned long long>(offset),
                                      static_cast<unsigned long long>(version));
                return false;
            }
            const char *augmentation =
                static_cast<const char *>(static_cast<const void *>(r.p));
            r.skip_string();
            c.code_alignment = r.uleb();
            c.data_alignment = r.sleb();
            if (version == 1)
                c.return_register = r.u8();
            else
                c.return_register = r.uleb();
            c.pointer_encoding = 0;
            if (augmentation[0] == 'z') {
                uint64_t size = r.uleb();
                const uint8_t *after = r.p + size;
                for (const char *a = augmentation + 1; *a && !r.bad; a++) {
                    if (*a == 'R')
                        c.pointer_encoding = static_cast<uint8_t>(r.u8());
                    else if (*a == 'L')
                        r.u8();
                    else if (*a == 'P') {
                        auto enc = static_cast<uint8_t>(r.u8());
                        if ((enc & 0x0f) == 0x04 || (enc & 0x0f) == 0x0b)
                            r.skip(4);
                        else
                            r.skip(8);
                    }
                }
                r.p = after;
            }
            c.initial = r.p;
            c.initial_end = record_end;
            if (r.bad || r.p > record_end) {
                *detail =
                    text_format("CIE at %#llx: the header leaves the record",
                                static_cast<unsigned long long>(offset));
                return false;
            }
            cies.push_back(c);
        } else {
            if (id > id_at) {
                *detail = text_format("FDE at %#llx: CIE pointer %#llx",
                                      static_cast<unsigned long long>(offset),
                                      static_cast<unsigned long long>(id));
                return false;
            }
            uint64_t cie_offset = id_at - id;
            const Cie *c = nullptr;
            for (int i = 0; i < std::ssize(cies); i++)
                if (cies[i].offset == cie_offset)
                    c = &cies[i];
            if (!c) {
                *detail =
                    text_format("FDE at %#llx: no CIE at %#llx",
                                static_cast<unsigned long long>(offset),
                                static_cast<unsigned long long>(cie_offset));
                return false;
            }
            /* pc_begin: PC-relative to a relocated symbol: its value + addend is the function's offset */
            auto field = static_cast<uint64_t>(r.p - bytes);
            bool found = false;
            uint64_t address = 0;
            for (int s = 0; s < std::ssize(o.sections) && !found; s++) {
                const Elf64_Shdr &rs = o.sections[s];
                if (rs.sh_type != SHT_RELA ||
                    rs.sh_info != static_cast<uint32_t>(eh))
                    continue;
                for (uint64_t k = 0; k < rs.sh_size / sizeof(Elf64_Rela); k++) {
                    Elf64_Rela rel;
                    memcpy(&rel, o.file + rs.sh_offset + k * sizeof rel,
                           sizeof rel);
                    uint64_t sym = rel.r_info >> 32;
                    if (rel.r_offset != field ||
                        sym >= static_cast<uint64_t>(
                                   static_cast<int>(o.symbols.size())))
                        continue;
                    address = o.symbols[static_cast<int>(sym)].st_value +
                              static_cast<uint64_t>(rel.r_addend);
                    found = true;
                    break;
                }
            }
            r.skip(4);
            uint64_t range = r.u32();
            if (!found || r.bad) {
                *detail = text_format(
                    "FDE at %#llx: pc_begin is not relocated against a symbol",
                    static_cast<unsigned long long>(offset));
                return false;
            }
            uint64_t augmentation_size = 0;
            /* a CIE with 'z' has the length of the augmentation data here */
            augmentation_size = r.uleb();
            r.skip(augmentation_size);
            fdes++;
            Function *f = nullptr;
            for (int i = 0; i < std::ssize(functions); i++)
                if (functions[i].address == address)
                    f = &functions[i];
            if (!f) {
                *detail = text_format("an FDE at %#llx is no function",
                                      static_cast<unsigned long long>(address));
                return false;
            }
            if (f->seen || f->size != range) {
                *detail =
                    text_format("FDE at %#llx covers %#llx, the function %#llx",
                                static_cast<unsigned long long>(address),
                                static_cast<unsigned long long>(range),
                                static_cast<unsigned long long>(f->size));
                return false;
            }
            f->seen = true;
            Frame initial, frame;
            int ignored = 0, rows = 1;
            if (!cfa_run(c->initial, c->initial_end, *c, initial, &initial,
                         &ignored, detail))
                return false;
            frame = initial;
            if (!cfa_run(r.p, record_end, *c, initial, &frame, &rows, detail))
                return false;
            if (rows > 1 &&
                !(frame.cfa_register == 29 && frame.cfa_offset == 16 &&
                  frame.saved[29] && frame.offset[29] == -16 &&
                  frame.saved[30] && frame.offset[30] == -8)) {
                *detail = text_format(
                    "FDE at %#llx ends at CFA=r%llu%+lld",
                    static_cast<unsigned long long>(address),
                    static_cast<unsigned long long>(frame.cfa_register),
                    static_cast<long long>(frame.cfa_offset));
                return false;
            }
        }
        offset += 4 + length;
    }
    if (fdes != std::ssize(functions)) {
        *detail = text_format("%d FDEs for %d functions", fdes,
                              static_cast<int>(functions.size()));
        return false;
    }
    return true;
}

} // namespace vtest_suite
