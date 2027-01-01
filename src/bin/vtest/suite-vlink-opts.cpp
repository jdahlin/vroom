/*
 * The vlink-opts suite: vlink's command-line options against ld.lld, the
 * old src/scripts/vlink-opts.py.  src/test/vlink-opts has the inputs (aarch64 objects and archives, made
 * once) and cases.txt, one `NAME|KIND|ARGUMENTS` line per case; expect/NAME.expect is what ld.lld
 * gave (made once, checked in).  Every link runs in this process (ld::ld_main, cwd the corpus),
 * with -T src/test/rt/link.ld where an image is compared.
 *   img, imgmsg  status, then the loaded image (objcopy -O binary: SHA-256, size) and the program
 *                headers; imgmsg: and lld's first error line when it fails
 *   rela         the relocations --emit-relocs keeps (lld's, in the order of the output sections)
 *   out          standard output (--print-gc-sections: the sections removed, in order)
 *   nm           -r of lazy archive members: the symbols of the result
 *   rgrp         -r, then linking its result: the image, and the section groups -r made
 *   add          vobjcopy with ARGUMENTS on a linked executable: its image, program headers and
 *                sections, and what the added ones (.added*) hold (llvm-objcopy's output is the same)
 *   dyn          a dynamic executable of the default layout (x86-64, dyn/): .dynsym sorted, DT_NEEDED
 *   err          lld's whole stderr (undefined symbols), the program name aside
 *                (range-*: vlink's own words for the errors lld gives)
 *   ver          --version names LLD, as scripts/ld-version.sh wants; --help lists the options
 * rgrp needs llvm-readelf (collection leaves those cases out without it).
 */
#include "collect.h"
#include "collector.h"
#include "common/digest.h"
#include <algorithm>
#include <array>
#include <elf.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

char *readelf_command = nullptr;

const char *phdr_name(uint32_t type)
{
    switch (type) {
    case PT_LOAD:
        return "LOAD";
    case PT_TLS:
        return "TLS";
    case PT_GNU_RELRO:
        return "GNU_RELRO";
    case PT_GNU_EH_FRAME:
        return "GNU_EH_FRAME";
    case PT_GNU_STACK:
        return "GNU_STACK";
    case PT_PHDR:
        return "PHDR";
    case PT_NOTE:
        return "NOTE";
    default:
        return nullptr;
    }
}

char *program_headers_text(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    char *text = text_dup("");
    if (!file || length < sizeof header)
        return text;
    memcpy(&header, file, sizeof header);
    for (int i = 0; i < header.e_phnum; i++) {
        Elf64_Phdr p = {};
        size_t at =
            header.e_phoff + static_cast<size_t>(i) * header.e_phentsize;
        if (at + sizeof p > length)
            break;
        memcpy(&p, file + at, sizeof p);
        const char *name = phdr_name(p.p_type);
        if (name)
            text = text_format(
                "%sphdr %s %llx %llx %llx %llx %llx %x %llx\n", text, name,
                static_cast<unsigned long long>(p.p_offset),
                static_cast<unsigned long long>(p.p_vaddr),
                static_cast<unsigned long long>(p.p_paddr),
                static_cast<unsigned long long>(p.p_filesz),
                static_cast<unsigned long long>(p.p_memsz), p.p_flags,
                static_cast<unsigned long long>(p.p_align));
    }
    free(file);
    return text;
}

/* the image of the link: base.third.obj is its objcopy -O binary; the program headers are of `executable` */
char *image_text(const char *executable, const char *binary)
{
    size_t length = 0;
    char *bytes = file_text(binary, &length);
    if (!bytes)
        return text_dup("image (none)\n");
    std::array<uint8_t, 32> digest = {};
    common::digest_sha256(bytes, length, digest.data());
    char *hex = text_dup("");
    for (uint8_t b : digest)
        hex = text_format("%s%02x", hex, b);
    free(bytes);
    return text_format("image sha256 %s %zu\n%s", hex, length,
                       program_headers_text(executable));
}

char *first_error(const char *path)
{
    size_t length = 0;
    char *text = file_text(path, &length);
    for (char *line = text; text && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        char *at = strstr(line, "error: ");
        if (at)
            return text_dup(at + 7);
        if (!end)
            break;
        line = end + 1;
    }
    return text_dup("");
}

/* the groups of a -r object, as readelf -g lists them: "group TYPE [FLAGS] member..." */
char *groups_text(const char *object)
{
    char *output =
        command_output(text_format("%s -gSW '%s'", readelf_command, object));
    char *text = text_dup("");
    bool open = false;
    for (char *line = output; output && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        std::array<char, 64> type = {};
        std::array<char, 256> flags = {};
        int index = 0;
        std::array<char, 256> name = {};
        int consumed = 0;
        if (sscanf(line, "%63s group section [%d] `.group' [%255[^]]] contains",
                   type.data(), &index, flags.data()) == 3) {
            if (open)
                text = text_format("%s\n", text);
            text =
                text_format("%sgroup %s %s", text, type.data(), flags.data());
            open = true;
        } else if (open &&
                   sscanf(line, " [ %d] %255s%n", &index, name.data(),
                          &consumed) == 2 &&
                   !line[consumed]) {
            text = text_format("%s %s", text, name.data());
        }
        if (!end)
            break;
        line = end + 1;
    }
    if (open)
        text = text_format("%s\n", text);
    return text;
}

/* the sections of an executable, and the contents of those named .added* */
char *sections_text(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    char *text = text_dup("");
    if (!file || length < sizeof header)
        return text;
    memcpy(&header, file, sizeof header);
    common::vector<Elf64_Shdr> sections;
    sections.resize(header.e_shnum);
    const size_t bytes = size_t{header.e_shnum} * sizeof(Elf64_Shdr);
    if (header.e_shoff > length || length - header.e_shoff < bytes ||
        header.e_shstrndx >= sections.size())
        return text_dup("sections past the end of the file\n");
    memcpy(static_cast<void *>(sections.data()), file + header.e_shoff, bytes);
    const Elf64_Shdr &names = sections[header.e_shstrndx];
    for (const Elf64_Shdr &s : sections) {
        const char *name = file + names.sh_offset + s.sh_name;
        text = text_format("%ssection '%s' type %u address %llx size %llu\n",
                           text, name, s.sh_type,
                           static_cast<unsigned long long>(s.sh_addr),
                           static_cast<unsigned long long>(s.sh_size));
        if (!strncmp(name, ".added", 6))
            text = text_format("%s%.*s\n", text, static_cast<int>(s.sh_size),
                               file + s.sh_offset);
    }
    free(file);
    return text;
}

const char *symbol_type_name(unsigned type)
{
    switch (type) {
    case STT_NOTYPE:
        return "notype";
    case STT_OBJECT:
        return "object";
    case STT_FUNC:
        return "function";
    default:
        return "other";
    }
}

const char *symbol_binding_name(unsigned binding)
{
    switch (binding) {
    case STB_GLOBAL:
        return "global";
    case STB_WEAK:
        return "weak";
    default:
        return "other";
    }
}

const char *symbol_visibility_name(unsigned visibility)
{
    switch (visibility) {
    case STV_DEFAULT:
        return "default";
    case STV_PROTECTED:
        return "protected";
    default:
        return "other";
    }
}

bool text_before(const char *a, const char *b)
{
    return strcmp(a, b) < 0;
}

/* the dynamic symbols of an image, sorted (the size of data too), and the libraries it needs */
char *dynamic_symbols_text(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    char *text = text_dup("");
    if (!file || length < sizeof header)
        return text;
    memcpy(&header, file, sizeof header);
    common::vector<Elf64_Shdr> sections;
    sections.resize(header.e_shnum);
    common::vector<char *> symbols;
    const size_t bytes = size_t{header.e_shnum} * sizeof(Elf64_Shdr);
    if (header.e_shoff > length || length - header.e_shoff < bytes)
        return text_dup("sections past the end of the file\n");
    memcpy(static_cast<void *>(sections.data()), file + header.e_shoff, bytes);
    for (const Elf64_Shdr &s : sections) {
        if (s.sh_type != SHT_DYNSYM && s.sh_type != SHT_DYNAMIC)
            continue;
        if (s.sh_offset > length || length - s.sh_offset < s.sh_size ||
            s.sh_link >= sections.size())
            return text_dup("a dynamic section past the end of the file\n");
        const char *names = file + sections[s.sh_link].sh_offset;
        for (size_t at = 0; s.sh_type == SHT_DYNAMIC && at < s.sh_size;
             at += sizeof(Elf64_Dyn)) {
            Elf64_Dyn entry = {};
            memcpy(&entry, file + s.sh_offset + at, sizeof entry);
            if (entry.d_tag == DT_NEEDED)
                text = text_format("%sneeded %s\n", text,
                                   names + entry.d_un.d_val);
            if (entry.d_tag == 0x70000005) // DT_AARCH64_VARIANT_PCS
                text = text_format("%svariant_pcs\n", text);
        }
        for (size_t at = sizeof(Elf64_Sym);
             s.sh_type == SHT_DYNSYM && at < s.sh_size;
             at += sizeof(Elf64_Sym)) {
            Elf64_Sym symbol = {};
            memcpy(&symbol, file + s.sh_offset + at, sizeof symbol);
            const unsigned type = ELF64_ST_TYPE(symbol.st_info);
            const char *what = "defined";
            if (symbol.st_shndx == SHN_UNDEF)
                what = "undefined";
            char *line = text_format(
                "%s %s %s %s %s", what, names + symbol.st_name,
                symbol_type_name(type),
                symbol_binding_name(ELF64_ST_BIND(symbol.st_info)),
                symbol_visibility_name(ELF64_ST_VISIBILITY(symbol.st_other)));
            if (symbol.st_other & 0x80) // STO_AARCH64_VARIANT_PCS
                line = text_format("%s variant_pcs", line);
            if (type == STT_OBJECT)
                line = text_format(
                    "%s %llu", line,
                    static_cast<unsigned long long>(symbol.st_size));
            symbols.push_back(line);
        }
    }
    std::sort(symbols.begin(), symbols.end(), text_before);
    for (const char *line : symbols)
        text = text_format("%s%s\n", text, line);
    free(file);
    return text;
}

/* the relocations kept in a linked image, in the file's order: the section they are of, the place, the type and the
   symbol (or its section) with the addend */
char *kept_relocations_text(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    char *text = text_dup("");
    if (!file || length < sizeof header)
        return text;
    memcpy(&header, file, sizeof header);
    common::vector<Elf64_Shdr> sections;
    sections.resize(header.e_shnum);
    const size_t bytes = size_t{header.e_shnum} * sizeof(Elf64_Shdr);
    if (header.e_shoff > length || length - header.e_shoff < bytes)
        return text_dup("sections past the end of the file\n");
    memcpy(static_cast<void *>(sections.data()), file + header.e_shoff, bytes);
    const char *section_names = file + sections[header.e_shstrndx].sh_offset;
    for (const Elf64_Shdr &s : sections) {
        if (s.sh_type != SHT_RELA || (s.sh_flags & SHF_ALLOC))
            continue;
        const Elf64_Shdr &symtab = sections[s.sh_link];
        const char *names = file + sections[symtab.sh_link].sh_offset;
        text = text_format("%s%s of %s\n", text, section_names + s.sh_name,
                           section_names + sections[s.sh_info].sh_name);
        for (size_t at = 0; at < s.sh_size; at += sizeof(Elf64_Rela)) {
            Elf64_Rela r = {};
            memcpy(&r, file + s.sh_offset + at, sizeof r);
            Elf64_Sym symbol = {};
            memcpy(&symbol,
                   file + symtab.sh_offset +
                       ELF64_R_SYM(r.r_info) * sizeof(Elf64_Sym),
                   sizeof symbol);
            const char *name = names + symbol.st_name;
            if (ELF64_ST_TYPE(symbol.st_info) == STT_SECTION)
                name = section_names + sections[symbol.st_shndx].sh_name;
            text = text_format(
                "%s%llx type %llu %s %lld\n", text,
                static_cast<unsigned long long>(r.r_offset),
                static_cast<unsigned long long>(ELF64_R_TYPE(r.r_info)), name,
                static_cast<long long>(r.r_addend));
        }
    }
    free(file);
    return text;
}

/* the words of each .note.gnu.property in a linked image */
char *property_notes_text(const char *path)
{
    size_t length = 0;
    char *file = file_text(path, &length);
    Elf64_Ehdr header = {};
    char *text = text_dup("");
    if (!file || length < sizeof header)
        return text;
    memcpy(&header, file, sizeof header);
    common::vector<Elf64_Shdr> sections;
    sections.resize(header.e_shnum);
    const size_t bytes = size_t{header.e_shnum} * sizeof(Elf64_Shdr);
    if (header.e_shoff > length || length - header.e_shoff < bytes)
        return text_dup("sections past the end of the file\n");
    memcpy(static_cast<void *>(sections.data()), file + header.e_shoff, bytes);
    const char *names = file + sections[header.e_shstrndx].sh_offset;
    for (const Elf64_Shdr &s : sections) {
        if (strcmp(names + s.sh_name, ".note.gnu.property"))
            continue;
        text = text_format("%snote", text);
        for (size_t at = 0; at + 4 <= s.sh_size; at += 4) {
            uint32_t word = 0;
            memcpy(&word, file + s.sh_offset + at, sizeof word);
            text = text_format("%s %x", text, word);
        }
        text = text_format("%s\n", text);
    }
    free(file);
    return text_format("status 0\n%s", text);
}

/* argument: "msg", "rgrp", "add", "dyn", "rela", "note" or "" */
char *link_render(const char *base, const char *argument)
{
    const bool rgrp = !strcmp(argument, "rgrp");
    const bool add = !strcmp(argument, "add");
    const char *suffix = "obj";
    if (rgrp || add)
        suffix = "alt.obj";
    char *linked = text_format("%s.%s", base, suffix);
    char *binary = text_format("%s.third.obj", base);
    char *text = nullptr;
    if (!strcmp(argument, "dyn")) {
        text = text_format("status 1\nerror: %s\n",
                           first_error(text_format("%s.p0.err", base)));
        if (file_exists(linked))
            text = text_format("status 0\n%s", dynamic_symbols_text(linked));
        unlink(linked);
        return text;
    }
    if (!strcmp(argument, "rela") && file_exists(linked)) {
        text = kept_relocations_text(linked);
        unlink(linked);
        return text;
    }
    if (!strcmp(argument, "note") && file_exists(linked)) {
        text = property_notes_text(linked);
        unlink(linked);
        return text;
    }
    if (!file_exists(linked)) {
        text = text_dup("status 1\n");
        if (!strcmp(argument, "msg"))
            text = text_format("%serror: %s\n", text,
                               first_error(text_format("%s.p0.err", base)));
        if (rgrp)
            text = text_format("%serror: %s\n", text,
                               first_error(text_format("%s.p1.err", base)));
    } else {
        text = text_format("status 0\n%s", image_text(linked, binary));
    }
    if (add)
        text = text_format("%s%s", text, sections_text(linked));
    if (rgrp)
        text =
            text_format("%s%s", text, groups_text(text_format("%s.obj", base)));
    unlink(linked);
    unlink(binary);
    return text;
}

/* a probe with the program and its arguments (a command line of vlink, vobjcopy or vnm, run in process) */
void tool_add(Test &test, const char *program,
              const common::vector<char *> &arguments, ProbeFormat format,
              const char *expect)
{
    test.probe(
        {.argv = {}, .format = format, .expectation = expect, .link = true});
    test.probe_argument(program);
    for (char *a : arguments)
        test.probe_argument(a);
}

void link_add(Test &test, const char *arguments, bool script,
              const char *output, ProbeFormat format = ProbeFormat::Stderr,
              const char *expect = "")
{
    common::vector<char *> argv;
    if (script) {
        argv.push_back(text_dup("-T"));
        argv.push_back(text_dup("../rt/link.ld"));
    }
    char *copy = text_dup(arguments);
    for (char *rest = copy, *word = nullptr; (word = strsep(&rest, " "));)
        if (*word)
            argv.push_back(word);
    argv.push_back(text_dup("-o"));
    argv.push_back(text_dup(output));
    tool_add(test, "vlink", argv, format, expect);
}

void objcopy_add(Test &test, const char *from)
{
    common::vector<char *> argv;
    for (const char *a : {"-O", "binary"})
        argv.push_back(text_dup(a));
    argv.push_back(text_dup(from));
    argv.push_back(text_dup("@THIRD_OBJECT@"));
    tool_add(test, "vobjcopy", argv, ProbeFormat::Stderr, "");
}

void rendered_add(Test &test, const char *argument, const char *expect)
{
    test.probe({.argv = {"vlink"},
                .format = ProbeFormat::Rendered,
                .expectation = expect,
                .render_argument = argument,
                .verify_reads_streams = true,
                .render = link_render});
}

void collect_vlink_opts(const Host &h, const Options &o, Collected *out)
{
    readelf_command = tool_path("llvm-readelf");
    char *directory = text_format("%s/src/test/vlink-opts", h.source_root);
    char *list = file_text(text_format("%s/cases.txt", directory), nullptr);
    Collector collector;
    for (char *line = list; list && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        char *rest = line;
        char *name = strsep(&rest, "|");
        char *kind = strsep(&rest, "|");
        char *arguments = rest;
        if (name && kind && arguments) {
            char *expect = text_format("%s/expect/%s.expect", directory, name);
            if (!strcmp(kind, "rgrp") && !readelf_command) {
                // dropped: needs llvm-readelf
            } else {
                Test &test = collector.test(name)
                                 .source(text_format("%s/cases.txt", directory))
                                 .directory(directory);
                if (!strcmp(kind, "img") || !strcmp(kind, "imgmsg")) {
                    link_add(test, arguments, true, "@OBJECT@");
                    objcopy_add(test, "@OBJECT@");
                    const char *mode = "";
                    if (!strcmp(kind, "imgmsg"))
                        mode = "msg";
                    rendered_add(test, mode, expect);
                } else if (!strcmp(kind, "dyn")) {
                    link_add(test,
                             text_format("-dynamic-linker "
                                         "/lib64/ld-linux-x86-64.so.2 %s",
                                         arguments),
                             false, "@OBJECT@");
                    rendered_add(test, "dyn", expect);
                } else if (!strcmp(kind, "rela") || !strcmp(kind, "note")) {
                    link_add(test, arguments, false, "@OBJECT@");
                    rendered_add(test, kind, expect);
                } else if (!strcmp(kind, "out")) {
                    link_add(test, arguments, true, "@OBJECT@",
                             ProbeFormat::Stdout, expect);
                } else if (!strcmp(kind, "nm")) {
                    link_add(test, arguments, false, "@OBJECT@");
                    common::vector<char *> nm;
                    nm.push_back(text_dup("@OBJECT@"));
                    tool_add(test, "vnm", nm, ProbeFormat::Stdout, expect);
                } else if (!strcmp(kind, "rgrp")) {
                    link_add(test, text_format("-r %s", arguments), false,
                             "@OBJECT@");
                    common::vector<char *> second;
                    for (const char *a : {"-T", "../rt/link.ld", "@OBJECT@",
                                          "-o", "@ALT_OBJECT@"})
                        second.push_back(text_dup(a));
                    tool_add(test, "vlink", second, ProbeFormat::Stderr, "");
                    objcopy_add(test, "@ALT_OBJECT@");
                    rendered_add(test, "rgrp", expect);
                } else if (!strcmp(kind, "add")) {
                    link_add(test, "a.o x.o", true, "@OBJECT@");
                    common::vector<char *> copy;
                    char *options = text_dup(arguments);
                    for (char *word = nullptr; (word = strsep(&options, " "));)
                        copy.push_back(word);
                    for (const char *a : {"@OBJECT@", "@ALT_OBJECT@"})
                        copy.push_back(text_dup(a));
                    tool_add(test, "vobjcopy", copy, ProbeFormat::Stderr, "");
                    objcopy_add(test, "@ALT_OBJECT@");
                    rendered_add(test, "add", expect);
                } else if (!strcmp(kind, "err")) {
                    link_add(test, arguments, false, "@OBJECT@",
                             ProbeFormat::Stderr, expect);
                } else if (!strcmp(kind, "ver")) {
                    common::vector<char *> v;
                    v.push_back(text_dup(arguments));
                    tool_add(test, "vlink", v, ProbeFormat::Stdout, expect);
                }
            }
        }
        if (!end)
            break;
        line = end + 1;
    }
    collector_cases("vlink-opts", collector, h, o, out);
}

Suite vlink_opts_suite = {.name = "vlink-opts",
                          .covers = "src/ld src/test/rt src/test/vlink-opts",
                          .about = "vlink's options against ld.lld's answers, "
                                   "checked in (src/test/vlink-opts)",
                          .collect = collect_vlink_opts,
                          .snapshot = true};
SuiteRegistration vlink_opts_registration(&vlink_opts_suite);

} // namespace

} // namespace vtest_suite
