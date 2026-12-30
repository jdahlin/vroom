// The cxx-target suite: what v++ does for the Windows x64 targets of the C and C++ front ends.  The expectations
// that were clang's and cl.exe's answers are written down here and in the fixtures' static_asserts.
//   msvc-pointer-casts  a pointer cast to a smaller integer: accepted for msvc, an error for Linux
//   c-msvc-model        datamodel.c passes -fsyntax-only and -c for the MSVC triple, both spellings
//   win64-macros        the six LLP64 macros
//   win64-llp64         win64-llp64.cpp's scalar and pointer model holds, MinGW and MSVC
//   coff-weak           weak definitions are weak externals, vague linkage COMDATs (coff-weak.c)
//   no-code             C++ code for MinGW is refused
//   msvc-refused        what Microsoft's ABI does in another way and is not made yet is an error (msvc-refused.cpp)
//   msvc-one-symbol     ... and what is made defines each symbol once (msvc-one-symbol.cpp)
//   msvc-initializers    the run-time library runs initializers in the order of the definitions (msvc-initializers.cpp)
//   msvc-modules        a module's names are plain, its classes' tables in each unit that uses them (../modules/classes)
//   msvc-sdk-forms      what Microsoft's headers are written with, by cl's names (msvc-sdk-forms.cpp)
//   macho-sections      a Mach-O object's sections lie in the file as they do in memory
//   macho-atoms         ... its symbols are atoms: a branch between two is a relocation, `used` and absolute symbols
//   macho-unwind        ... a function unwinds by the compact encoding clang gives it, in the object and once linked
//   layout-ms/NAME, layout-ms-random/NAME   the Microsoft layout of each fixture's classes
#include "check.h"
#include "collector.h"
#include "ld/ld.h"
#include "port/file.h"
#include "port/tree.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct TargetContext {
    char *root = nullptr;
    char *scratch = nullptr;
    common::vector<char *> layouts; /* the fixtures, from src/test/cxx */
};

TargetContext target;

struct Run {
    int status = 0;
    char *err = nullptr;
    char *out = nullptr;
};

Run vxx_run(std::initializer_list<const char *> flags, const char *source,
            const char *extra = nullptr, const char *extra2 = nullptr)
{
    common::vector<char *> args;
    for (const char *f : flags)
        args.push_back(text_dup(f));
    if (extra)
        args.push_back(text_dup(extra));
    if (extra2)
        args.push_back(text_dup(extra2));
    args.push_back(text_format("%s/%s", target.root, source));
    Run r;
    r.status = compile_capture(target.root, args.data(),
                               static_cast<int>(args.size()), &r.err, &r.out);
    return r;
}

char *object_path(int index)
{
    return text_format("%s/target-%d.obj", target.scratch, index);
}

/* a line of the assembly TEXT ends with DIRECTIVE and then NAME */
bool has_line(const char *text, const char *directive, const char *name)
{
    char *end = text_format("%s%s\n", directive, name);
    bool found = strstr(text, end) != nullptr;
    free(end);
    return found;
}

char *casts_judge()
{
    const char *cast = "src/test/cxx/target/msvc-pointer-to-small-int.cpp";
    for (int k = 0; k < 2; k++) {
        const char *triple = "--target=x86_64-pc-windows-msvc";
        if (k == 1)
            triple = "--target=x86_64-linux-gnu";
        bool rejected = k == 1;
        const char *should = "accepted";
        if (rejected)
            should = "an error";
        Run r = vxx_run({triple, "-x", "c++", "-fsyntax-only"}, cast);
        bool diagnosed =
            r.status == 1 && strstr(r.err, "expr.reinterpret.cast");
        if (rejected != diagnosed || (!rejected && r.status))
            return text_format("%s: a pointer cast to a smaller integer should "
                               "be %s: %s",
                               triple, should, r.err);
    }
    const char *nul = "src/test/cxx/target/msvc-nullptr-to-small-int.cpp";
    for (const char *triple : std::array<const char *, 2>{
             "--target=x86_64-pc-windows-msvc", "--target=x86_64-linux-gnu"}) {
        Run r = vxx_run({triple, "-x", "c++", "-fsyntax-only"}, nul);
        if (r.status != 1 || !strstr(r.err, "expr.reinterpret.cast"))
            return text_format("%s: reinterpret_cast<short>(nullptr) should "
                               "be an error: %s",
                               triple, r.err);
    }
    return nullptr;
}

char *c_model_judge(int index)
{
    const char *source = "src/test/msvc-interop/datamodel.c";
    for (int spelling = 0; spelling < 2; spelling++) {
        const char *a = "--target=x86_64-pc-windows-msvc";
        const char *b = nullptr;
        if (spelling == 1) {
            a = "-target";
            b = "x86_64-pc-windows-msvc";
        }
        Run r = vxx_run({"-x", "c", "-std=c17", "-fsyntax-only"}, source, a, b);
        if (r.status || *r.err)
            return text_format("MSVC C model rejected: %s", r.err);
        char *obj = object_path(index);
        common::vector<char *> args;
        for (const char *f : std::array<const char *, 6>{"-x", "c", "-std=c17",
                                                         "-c", a, nullptr})
            if (f)
                args.push_back(text_dup(f));
        if (b)
            args.push_back(text_dup(b));
        args.push_back(text_format("%s/%s", target.root, source));
        args.push_back(text_dup("-o"));
        args.push_back(obj);
        char *err = nullptr;
        int status =
            compile_capture(target.root, args.data(),
                            static_cast<int>(args.size()), &err, nullptr);
        bool made = access(obj, F_OK) == 0;
        unlink(obj);
        if (status || !made)
            return text_format("MSVC C object generation failed: %s", err);
    }
    return nullptr;
}

/* weak definitions are weak externals (.weak), which another object's
   definition replaces; vague linkage is a COMDAT (discard) */
char *coff_weak_judge()
{
    Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c", "-std=gnu11",
                     "-S", "-o", "-"},
                    "src/test/cxx/target/coff-weak.c");
    if (r.status)
        return text_dup(r.err);
    for (const char *name : {"weak_function", "weak_variable", "weak_zero"}) {
        if (!has_line(r.out, "\t.weak\t", name))
            return text_format("%s: not a weak external", name);
        if (has_line(r.out, ",discard,", name))
            return text_format("%s: in a COMDAT", name);
    }
    if (!has_line(r.out, ",discard,", "inline_function") ||
        has_line(r.out, "\t.weak\t", "inline_function"))
        return text_dup("inline_function: not a COMDAT");
    return nullptr;
}

/* the macros clang gives for the target (checked when written) */
char *win64_macros_judge()
{
    char *empty = text_format("%s/empty.cpp", target.scratch);
    if (FILE *f = fopen(empty, "wb"))
        fclose(f);
    common::vector<char *> args;
    for (const char *a :
         {"--target=x86_64-w64-mingw32", "-x", "c++", "-dM", "-E"})
        args.push_back(text_dup(a));
    args.push_back(empty);
    char *err = nullptr, *defs = nullptr;
    compile_capture(target.root, args.data(), static_cast<int>(args.size()),
                    &err, &defs);
    for (const char *wanted :
         {"#define __SIZE_TYPE__ long long unsigned int\n",
          "#define __PTRDIFF_TYPE__ long long int\n",
          "#define __SIZEOF_LONG__ 4\n", "#define __SIZEOF_POINTER__ 8\n",
          "#define __LDBL_MANT_DIG__ 64\n", "#define __WCHAR_WIDTH__ 16\n"}) {
        const char *at = strstr(defs, wanted);
        if (!at || (at != defs && at[-1] != '\n'))
            return text_format("Windows x64 macros differ: no %s", wanted);
    }
    return nullptr;
}

uint64_t little_endian(const char *at, int bytes)
{
    uint64_t value = 0;
    for (int i = bytes - 1; i >= 0; i--)
        value = value << 8 | static_cast<unsigned char>(at[i]);
    return value;
}

/* mach-o/loader.h: the header's 32 bytes, then an object's one
   LC_SEGMENT_64 (vmsize at 32, filesize at 48, nsects at 64) and its
   section_64s of 80 bytes (addr at 32, size at 40, offset at 48).  ld and
   llvm-objdump refuse a segment with more bytes than addresses */
char *macho_sections_judge(int index)
{
    char *object = object_path(index);
    Run r = vxx_run({"--target=arm64-apple-macos", "-O2", "-c", "-o", object},
                    "src/test/cxx/target/macho-sections.cpp");
    if (r.status)
        return text_dup(r.err);
    size_t length = 0;
    char *bytes = file_text(object, &length);
    unlink(object);
    if (!bytes || length < 32 + 72 || little_endian(bytes + 32, 4) != 0x19)
        return text_dup("no Mach-O object with a segment");
    const char *segment = bytes + 32;
    uint64_t sections = little_endian(segment + 64, 4);
    if (sections < 2 || length < 32 + 72 + sections * 80)
        return text_dup("under two sections");
    if (little_endian(segment + 48, 8) > little_endian(segment + 32, 8))
        return text_dup("the segment has more bytes than addresses");
    const char *first = segment + 72;
    for (uint64_t i = 1; i < sections; i++) {
        const char *section = first + i * 80;
        uint64_t offset = little_endian(section + 48, 4);
        if (offset && offset - little_endian(first + 48, 4) !=
                          little_endian(section + 32, 8))
            return text_format("%.16s: at %llu in the file", section,
                               static_cast<unsigned long long>(offset));
    }
    return nullptr;
}

/* C++ code for a target whose names, exceptions and layout lowering
   does not know is refused, not made with Linux's */
char *no_code_judge()
{
    Run r =
        vxx_run({"--target=x86_64-w64-mingw32", "-x", "c++", "-S", "-o", "-"},
                "src/test/cxx/target/win64-llp64.cpp");
    if (r.status != 1 || *r.out ||
        !strstr(r.err, "C++ code is not generated for this target yet"))
        return text_format("exit %d: %s", r.status, r.err);
    return nullptr;
}

/* no symbol of msvc-one-symbol.cpp is defined twice, and none is reached
   through a .refptr */
char *msvc_one_symbol_judge()
{
    const char *source = "src/test/cxx/target/msvc-one-symbol.cpp";
    for (const char *form : std::array<const char *, 2>{"-c", "-S"}) {
        Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                         "-std=c++20", "-O0", form, "-o", "-"},
                        source);
        if (r.status)
            return text_format("%s: exit %d: %s", form, r.status, r.err);
        if (strstr(r.out, ".refptr"))
            return text_dup("extern data is read through a .refptr");
    }
    return nullptr;
}

char *msvc_sdk_forms_judge()
{
    Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                     "-std=c++20", "-O0", "-S", "-o", "-"},
                    "src/test/cxx/target/msvc-sdk-forms.cpp");
    if (r.status || *r.err)
        return text_format("exit %d: %s", r.status, r.err);
    for (const char *symbol :
         {"\"?narrow@@3PAHA\":", "\"?f@?$Named@PBX@@SAHXZ\":",
          "\"?f@?$Named@QAH@@SAHXZ\":", "\"?f@?$Named@PEAPAD@@SAHXZ\":"})
        if (!strstr(r.out, symbol))
            return text_format("no symbol %s", symbol);
    if (!strstr(r.out, "fill") || strstr(r.out, ".globl\tfill") ||
        strstr(r.out, ".globl\t\"?fill"))
        return text_dup("fill is not internal");
    return nullptr;
}

/* the sections of msvc-initializers.cpp's object whose addresses the run-time
   library calls: the linker keeps their order, by number, so that an inline
   variable is initialized between those defined before and after it
   ([basic.start.dynamic]/3); it is of a COMDAT group (*), dropped with it; the first is written by hand */
char *msvc_initializers_judge()
{
    char *path = text_format("%s/msvc-initializers.obj", target.scratch);
    Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                     "-std=c++20", "-fno-exceptions", "-c", "-o", path},
                    "src/test/cxx/target/msvc-initializers.cpp");
    if (r.status)
        return text_format("exit %d: %s", r.status, r.err);
    size_t length = 0;
    char *object = file_text(path, &length);
    constexpr size_t header = 20, section = 40;
    if (!object || length < header)
        return text_dup("no object");
    uint16_t count = 0;
    memcpy(&count, object + 2, sizeof count);
    char *order = text_dup("");
    for (size_t i = 0; i < count; i++) {
        const char *at = object + header + i * section;
        if (at + section > object + length)
            return text_dup("a truncated object");
        if (memcmp(at, ".CRT$X", 6))
            continue;
        uint32_t size = 0;
        uint32_t flags = 0;
        memcpy(&size, at + 16, sizeof size);
        memcpy(&flags, at + 36, sizeof flags);
        constexpr uint32_t comdat = 0x1000;
        const char *mark = "";
        if (flags & comdat)
            mark = "*";
        order = text_format("%s%.2s%u%s ", order, at + 6, size / 8, mark);
    }
    const char *expected = "CU1 CU2 CU1* CU1 CU1* DU1 DU1* CC1 CL1 ";
    if (strcmp(order, expected))
        return text_format("%s, not %s", order, expected);
    r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++", "-std=c++20",
                 "-fno-exceptions", "-S", "-o", "-"},
                "src/test/cxx/target/msvc-initializers.cpp");
    for (const char *text :
         {R"(.CRT$XCU,"dr",associative,"?shared@@3HA")",
          "/include:?shared@@3HA\"", "/include:__dyn_tls_init\"",
          ".CRT$XCA00101,\"dr\"", ".CRT$XCC,\"dr\"", ".CRT$XCC00201,\"dr\"",
          ".CRT$XCL,\"dr\"", ".CRT$XCT00401,\"dr\"", ".CRT$XCU,\"dr\",unique"})
        if (!strstr(r.out, text))
            return text_format("no %s", text);
    return nullptr;
}

/* [impl.clang]: a module's entities have their plain symbols, and its unit
   registers its own initialization; the tables of a class of it are defined,
   one of them kept, in every unit that uses them */
char *msvc_modules_judge()
{
    const char *triple = "--target=x86_64-pc-windows-msvc";
    char *file = text_format("%s/shapes.pcm", target.scratch);
    Run unit = vxx_run({triple, "-std=c++20", "-fno-exceptions", "-S", "-o",
                        "-", text_format("-fmodule-output=%s", file)},
                       "src/test/cxx/modules/classes/1-shapes.cppm");
    if (unit.status)
        return text_format("the module: exit %d: %s", unit.status, unit.err);
    Run user = vxx_run({triple, "-std=c++20", "-fno-exceptions", "-S", "-o",
                        "-", text_format("-fmodule-file=shapes=%s", file)},
                       "src/test/cxx/modules/classes/main.cpp");
    if (user.status)
        return text_format("its importer: exit %d: %s", user.status, user.err);
    for (const char *text : {unit.out, user.out})
        if (!strstr(text, R"("dr",largest,"??_7Square@@6B@")"))
            return text_dup("Square's table is not one of several");
    if (!strstr(unit.out, "\"?made@Square@@2HA\":") ||
        strstr(user.out, "\"?made@Square@@2HA\":"))
        return text_dup("Square::made is not the module's alone");
    return nullptr;
}

/* entry NAME of a Mach-O object's symbol table, and its number; null: none */
const char *macho_symbol(const char *bytes, size_t length, const char *name,
                         uint32_t *number)
{
    uint64_t commands = little_endian(bytes + 16, 4);
    size_t at = 32;
    for (uint64_t i = 0; i < commands && at + 24 <= length; i++) {
        if (little_endian(bytes + at, 4) == 2) { /* LC_SYMTAB */
            uint64_t symbols = little_endian(bytes + at + 8, 4);
            uint64_t count = little_endian(bytes + at + 12, 4);
            const char *names = bytes + little_endian(bytes + at + 16, 4);
            for (uint32_t k = 0; k < count; k++) {
                const char *entry = bytes + symbols + size_t{16} * k;
                if (strcmp(names + little_endian(entry, 4), name) != 0)
                    continue;
                *number = k;
                return entry;
            }
            return nullptr;
        }
        at += little_endian(bytes + at + 4, 4);
    }
    return nullptr;
}

char *macho_atoms_judge(int index)
{
    char *object = object_path(index);
    Run r = vxx_run(
        {"--target=arm64-apple-macos", "-x", "c", "-O2", "-c", "-o", object},
        "src/test/cxx/target/macho-atoms.c");
    if (r.status)
        return text_dup(r.err);
    size_t length = 0;
    char *bytes = file_text(object, &length);
    unlink(object);
    if (!bytes || length < 32 + 72 + 80)
        return text_dup("no Mach-O object");
    if (!(little_endian(bytes + 24, 4) & 0x2000))
        return text_dup("no MH_SUBSECTIONS_VIA_SYMBOLS");
    uint32_t weak = 0;
    uint32_t other = 0;
    const char *entry = macho_symbol(bytes, length, "_kept", &other);
    if (!entry || !(little_endian(entry + 6, 2) & 0x20))
        return text_dup("_kept: used, but not N_NO_DEAD_STRIP");
    entry = macho_symbol(bytes, length, "_fixed", &other);
    if (!entry || entry[4] != 3 || little_endian(entry + 8, 8) != 0x1234)
        return text_dup("_fixed: not an external N_ABS of 0x1234");
    if (!macho_symbol(bytes, length, "_replaceable", &weak))
        return text_dup("_replaceable: no symbol");
    const char *code = bytes + 32 + 72; /* __text is the first section */
    uint64_t relocations = little_endian(code + 56, 4);
    uint64_t count = little_endian(code + 60, 4);
    for (uint64_t i = 0; i < count; i++) {
        uint64_t word = little_endian(bytes + relocations + i * 8 + 4, 4);
        if (word >> 28 == 2 && (word & 0xffffff) == weak) /* BRANCH26 */
            return nullptr;
    }
    return text_dup("no BRANCH26 to _replaceable, which is weak");
}

/* section NAME of a Mach-O file, in any segment; null: none */
const char *macho_section(const char *bytes, size_t length, const char *name)
{
    uint64_t commands = little_endian(bytes + 16, 4);
    size_t at = 32;
    for (uint64_t i = 0; i < commands && at + 72 <= length; i++) {
        if (little_endian(bytes + at, 4) == 0x19) { /* LC_SEGMENT_64 */
            uint64_t sections = little_endian(bytes + at + 64, 4);
            for (uint64_t k = 0; k < sections; k++) {
                const char *section = bytes + at + 72 + k * 80;
                if (!strncmp(section, name, 16))
                    return section;
            }
        }
        at += little_endian(bytes + at + 4, 4);
    }
    return nullptr;
}

/* the encoding __unwind_info gives the function at an offset of the image, as
   the unwinder searches it (regular pages); 0: none */
uint64_t unwind_encoding(const char *info, uint64_t function)
{
    const char *index = info + little_endian(info + 20, 4);
    uint64_t pages = little_endian(info + 24, 4) - 1;
    uint64_t page = 0;
    while (page + 1 < pages &&
           little_endian(index + 12 * (page + 1), 4) <= function)
        page++;
    const char *second = info + little_endian(index + 12 * page + 4, 4);
    const char *entry = second + little_endian(second + 4, 2);
    uint64_t entries = little_endian(second + 6, 2);
    uint64_t encoding = 0;
    for (uint64_t i = 0; i < entries; i++)
        if (little_endian(entry + 8 * i, 4) <= function)
            encoding = little_endian(entry + 8 * i + 4, 4);
    return encoding;
}

char *macho_unwind_judge(int index)
{
    char *object = object_path(index);
    char *image = text_format("%s.exe", object);
    Run r = vxx_run({"--target=arm64-apple-macos", "-x", "c++", "-std=c++20",
                     "-O2", "-fno-inline", "-c", "-o", object},
                    "src/test/cxx/target/macho-unwind.cpp");
    if (r.status)
        return text_dup(r.err);
    size_t length = 0;
    char *bytes = file_text(object, &length);
    if (!bytes || !macho_section(bytes, length, "__compact_unwind"))
        return text_dup("no __compact_unwind");
    if (!macho_section(bytes, length, "__eh_frame"))
        return text_dup("no __eh_frame, which describes _odd");

    setenv("SDKROOT",
           text_format("%s/src/test/cxx/target/macos-sdk", target.root), 1);
    std::array<char *, 6> link = {
        text_dup("vlink"), text_dup("-o"), image, object,
        text_dup("-lc++"), nullptr};
    int status = ld::ld_main(5, link.data(), port::CURRENT_DIR, stderr);
    unlink(object);
    if (status)
        return text_dup("the link failed");
    bytes = file_text(image, &length);
    unlink(image);
    const char *info = macho_section(bytes, length, "__unwind_info");
    if (!info)
        return text_dup("no __unwind_info");
    info = bytes + little_endian(info + 48, 4);
    struct Expected {
        const char *name;
        uint64_t mask, encoding;
    };
    /* a frame with an LSDA and the first personality routine; no frame, no
       stack; DWARF */
    for (const Expected &e : std::array<Expected, 3>{
             {{.name = "_caught", .mask = 0xff000000, .encoding = 0x54000000},
              {.name = "_leaf", .mask = 0xffffffff, .encoding = 0x02000000},
              {.name = "_odd", .mask = 0xff000000, .encoding = 0x03000000}}}) {
        uint32_t number = 0;
        const char *symbol = macho_symbol(bytes, length, e.name, &number);
        if (!symbol)
            return text_format("no symbol %s", e.name);
        uint64_t encoding =
            unwind_encoding(info, little_endian(symbol + 8, 8) - 0x100000000);
        if ((encoding & e.mask) != e.encoding)
            return text_format("%s: encoding %#llx", e.name,
                               static_cast<unsigned long long>(encoding));
    }
    return nullptr;
}

/* each case of msvc-refused.cpp is one error, with its reason */
char *msvc_refused_judge()
{
    const std::array<const char *, 17> reasons = {
        "a function with this many initialized thread_local variables",
        "the address of a subobject in a Microsoft name",
        "a function type whose parameter is written as an array",
        "a function type whose parameter is written as an array",
        "cannot pass object of non-trivial type",
        "of non-trivially-copyable type",
        "parameters are not all scalars",
        "a pointer to member function of a class with virtual bases",
        "the place Microsoft's compiler gives this member",
        "a member that points to a member of a class",
        "a member that points to a member of a class",
        "overloads with one name by Microsoft's ABI",
        "a variable that code initializes after #pragma init_seg",
        "__builtin_alloca in a handler",
        "reading an object of this type",
        "lowering a function of this return type",
        "lowering a call of this signature"};
    for (size_t i = 0; i < reasons.size(); i++) {
        char *which = text_format("-DREFUSED=%zu", i + 1);
        Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                         "-std=c++20", "-S", "-o", "-", which},
                        "src/test/cxx/target/msvc-refused.cpp");
        if (r.status != 1 || *r.out || !strstr(r.err, reasons[i]))
            return text_format("%s: exit %d, not refused for %s: %s", which,
                               r.status, reasons[i], r.err);
        free(which);
    }
    Run r = vxx_run({"--target=x86_64-pc-windows-msvc", "-x", "c++",
                     "-fasync-exceptions", "-S", "-o", "-"},
                    "src/test/cxx/target/msvc-refused.cpp");
    if (r.status != 1 || *r.out ||
        !strstr(r.err,
                "running destructors for a fault is not implemented yet"))
        return text_format("-fasync-exceptions: exit %d: %s", r.status, r.err);
    return nullptr;
}

/* a file whose static_asserts hold the target's sizes, alignments and
   offsets: accepted without a message */
char *asserted_judge(const char *triple, const char *source)
{
    Run r = vxx_run({triple, "-x", "c++", "-std=c++20", "-Wno-invalid-offsetof",
                     "-fsyntax-only"},
                    source);
    if (r.status || *r.err)
        return text_format("%s: %s", triple, r.err);
    return nullptr;
}

constexpr int fixed_cases = 14;

char *judge_target(void *, const Instance &instance)
{
    int index = instance.index;
    switch (index) {
    case 0:
        return casts_judge();
    case 1:
        return c_model_judge(index);
    case 2:
        return win64_macros_judge();
    case 3:
        for (const char *triple :
             {"--target=x86_64-w64-mingw32", "--target=x86_64-pc-windows-msvc"})
            if (char *bad = asserted_judge(
                    triple, "src/test/cxx/target/win64-llp64.cpp"))
                return bad;
        return nullptr;
    case 4:
        return coff_weak_judge();
    case 5:
        return no_code_judge();
    case 6:
        return macho_sections_judge(index);
    case 7:
        return msvc_refused_judge();
    case 8:
        return msvc_one_symbol_judge();
    case 9:
        return msvc_initializers_judge();
    case 10:
        return msvc_sdk_forms_judge();
    case 11:
        return macho_atoms_judge(index);
    case 12:
        return macho_unwind_judge(index);
    case 13:
        return msvc_modules_judge();
    default:
        return asserted_judge("--target=x86_64-pc-windows-msvc",
                              text_format("src/test/cxx/%s",
                                          target.layouts[index - fixed_cases]));
    }
}

int run_target(const Host &h, const Options &o)
{
    target.root = text_dup(h.source_root);
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    target.scratch = text_format("%s/cxx-target", scratch);
    if (!port::tree_make(target.scratch))
        return 1;
    Collector collector;
    for (const char *name :
         {"msvc-pointer-casts", "c-msvc-model", "win64-macros", "win64-llp64",
          "coff-weak", "no-code", "macho-sections", "msvc-refused",
          "msvc-one-symbol", "msvc-initializers", "msvc-sdk-forms",
          "macho-atoms", "macho-unwind", "msvc-modules"})
        collector.test(name);
    const std::array<const char *, 1> suffixes = {".cpp"};
    for (const char *directory : {"layout-ms", "layout-ms-random"}) {
        common::vector<char *> files;
        files_below(text_format("%s/src/test/cxx/%s", h.source_root, directory),
                    suffixes.data(), 1, &files);
        for (char *file : files) {
            char *name = text_format("%s/%s", directory, file);
            target.layouts.push_back(name);
            collector.test(name);
        }
    }
    return collector_run("cxx-target", collector, judge_target, nullptr, o,
                         true);
}

Suite target_suite = {
    .name = "cxx-target",
    .covers = "src/frontend/cplusplus src/test/cxx/layout-ms "
              "src/test/cxx/layout-ms-random src/test/cxx/target "
              "src/test/msvc-interop",
    .about = "the Windows x64 targets of the C and C++ front "
             "ends: data models, MS layouts, weak definitions",
    .run = run_target};
SuiteRegistration target_registration(&target_suite);

} // namespace

} // namespace vtest_suite
