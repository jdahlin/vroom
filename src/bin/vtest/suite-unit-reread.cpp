/*
 * A unit as an object for link-time optimization holds it (doc/PLAN-lto.md, L2): each C++ program of
 * src/test/cxx/run compiled for x86-64 twice, from the unit the front end made and, with -fvir-reread, from the same
 * unit written as bytes and read back.  The two objects are the same bytes, with -g too.  So is the one that a link
 * makes of the program's object of -flto, whose functions and variables have sections of their own.  The programs with directives (options or conditions of their own) are left
 * out.
 */
#include "check.h"
#include "collector.h"
#include "vroom/link-time.h"
#include <elf.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

struct Context {
    char *root = nullptr, *work = nullptr;
    const char *intrinsics = nullptr;
};

char *compile(const Context *c, const char *flags, const char *way,
              bool has_sections, const char *source, const char *output)
{
    common::vector<char *> a;
    a.push_back(text_dup("--target=x86_64-linux-gnu"));
    a.push_back(text_dup("-nostdinc"));
    a.push_back(text_dup("-I"));
    a.push_back(text_format("%s/src/test/rt/include", c->root));
    a.push_back(text_dup("-isystem"));
    a.push_back(text_format("%s/src/headers/freestanding", c->root));
    if (c->intrinsics) {
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(c->intrinsics));
    }
    a.push_back(text_dup("-std=c++20"));
    a.push_back(text_dup("-w"));
    /* "O2-g": the level, then what comes with it */
    a.push_back(text_format("-%.2s", flags));
    if (flags[2])
        a.push_back(text_dup(flags + 2));
    if (way)
        a.push_back(text_dup(way));
    if (has_sections) {
        a.push_back(text_dup("-ffunction-sections"));
        a.push_back(text_dup("-fdata-sections"));
    }
    a.push_back(text_dup("-c"));
    a.push_back(text_dup(source));
    a.push_back(text_dup("-o"));
    a.push_back(text_dup(output));
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("does not compile: %.300s", text_or_empty(err));
    return nullptr;
}

/* the object of -flto at `path` replaced by what a link makes of its unit */
char *compile_unit(const char *path)
{
    size_t size = 0;
    char *bytes = file_text(path, &size);
    if (!bytes || size < sizeof(Elf64_Ehdr))
        return text_dup("no object of -flto");
    Elf64_Ehdr header;
    memcpy(&header, bytes, sizeof header);
    common::vector<Elf64_Shdr> sections;
    sections.resize(header.e_shnum);
    memcpy(sections.data(), bytes + header.e_shoff,
           sections.size() * sizeof(Elf64_Shdr));
    const char *names = bytes + sections[header.e_shstrndx].sh_offset;
    ld::LinkUnit unit = {.path = path};
    for (const Elf64_Shdr &section : sections)
        if (!strcmp(names + section.sh_name, ".vroom.unit")) {
            unit.bytes = static_cast<const uint8_t *>(
                static_cast<const void *>(bytes + section.sh_offset));
            unit.size = section.sh_size;
        }
    if (!unit.bytes)
        return text_dup("-flto gives an object without a unit");
    const common::MessageSink messages = {
        .take = [](void *, const common::Message &message) {
            fprintf(stderr, "%.*s\n", static_cast<int>(message.text.size()),
                    message.text.data());
        }};
    if (!vroom::link_units_compile(nullptr, &unit, 1, messages))
        return text_dup("the unit of -flto does not compile");
    FILE *file = fopen(path, "wb");
    const bool is_written = file && fwrite(unit.object, 1, unit.object_size,
                                           file) == unit.object_size;
    if (file)
        fclose(file);
    free(unit.object);
    free(bytes);
    if (!is_written)
        return text_format("cannot write %s", path);
    return nullptr;
}

/* a section with a symbol the source calls `used` is retained in a link's object alone: SHF_GNU_RETAIN, and the OS/ABI
   that says the flag is GNU's, taken out */
void retention_clear(char *bytes, size_t size)
{
    constexpr Elf64_Xword retained = 0x200000;
    Elf64_Ehdr header;
    if (size < sizeof header)
        return;
    memcpy(&header, bytes, sizeof header);
    bytes[EI_OSABI] = ELFOSABI_NONE;
    for (size_t i = 0; i < header.e_shnum; i++) {
        Elf64_Shdr section;
        char *at = bytes + header.e_shoff + i * sizeof section;
        memcpy(&section, at, sizeof section);
        section.sh_flags &= ~retained;
        memcpy(at, &section, sizeof section);
    }
}

char *judge(void *context, const Instance &instance)
{
    const auto *c = static_cast<const Context *>(context);
    const char *name = instance.value("program");
    const char *flags = instance.value("options");
    const char *way = instance.value("way");
    char *source = text_format("%s/src/test/cxx/run/%s", c->root, name);
    char *plain = text_format("%s/%s.%s%s.plain.o", c->work, name, flags, way);
    char *reread =
        text_format("%s/%s.%s%s.reread.o", c->work, name, flags, way);
    const bool is_linked = !strcmp(way, "-flto");
    char *why = compile(c, flags, nullptr, is_linked, source, plain);
    if (!why)
        why = compile(c, flags, way, false, source, reread);
    if (!why && is_linked)
        why = compile_unit(reread);
    if (why)
        return why;
    size_t plain_size = 0, reread_size = 0;
    char *plain_bytes = file_text(plain, &plain_size);
    char *reread_bytes = file_text(reread, &reread_size);
    if (!plain_bytes || !reread_bytes || !plain_size)
        return text_dup("no object");
    if (is_linked) {
        retention_clear(plain_bytes, plain_size);
        retention_clear(reread_bytes, reread_size);
    }
    if (plain_size != reread_size ||
        memcmp(plain_bytes, reread_bytes, plain_size) != 0)
        return text_format("%s changes the object: %s and %s", way, plain,
                           reread);
    remove(plain);
    remove(reread);
    return nullptr;
}

/* options or conditions of its own (cxx-run-flags:, //% flags and the like), or x86-64's intrinsic headers, which are
   clang's, on a host without them */
bool is_left_out(const char *path, bool has_intrinsics)
{
    constexpr std::string_view include = "#include \"../../vcc/";
    size_t size = 0;
    char *text = file_text(path, &size);
    if (!text)
        return true;
    bool is_out = strstr(text, "cxx-run-") || strstr(text, "//%") ||
                  (!has_intrinsics && (strstr(text, "mmintrin.h>") ||
                                       strstr(text, "x86intrin.h>")));
    /* (a program that is one of C's: what that one includes) */
    if (const char *shared = strstr(text, include.data()); shared && !is_out) {
        const char *name = shared + include.size();
        is_out = is_left_out(
            text_format("%.*s/../../vcc/%.*s",
                        static_cast<int>(strrchr(path, '/') - path), path,
                        static_cast<int>(strcspn(name, "\"")), name),
            has_intrinsics);
    }
    free(text);
    return is_out;
}

int run_suite(const Host &h, const Options &o)
{
    static Context c;
    c.root = text_dup(h.source_root);
    c.intrinsics = h.intrinsics_include;
    mkdir(text_format("%s/build", c.root), 0777);
    c.work = text_format("%s/build/vtest-unit-reread", c.root);
    mkdir(c.work, 0777);
    char **names = nullptr;
    const int count = directory_names(
        text_format("%s/src/test/cxx/run", c.root), ".cpp", &names);
    common::vector<const char *> programs;
    for (int i = 0; i < count; i++)
        if (!is_left_out(
                text_format("%s/src/test/cxx/run/%s", c.root, names[i]),
                c.intrinsics != nullptr))
            programs.push_back(names[i]);
    Collector collector;
    collector.test("same")
        .parametrize("program", programs.data(),
                     static_cast<int>(programs.size()))
        .parametrize("options", {"O0", "O2-g"})
        .parametrize("way", {"-fvir-reread", "-flto"});
    return collector_run("unit-reread", collector, judge, &c, o, true);
}

Suite reread_suite = {
    .name = "unit-reread",
    .covers = "src/test/cxx/run",
    .about = "a C++ unit written and read back compiles to the same object",
    .run = run_suite};
SuiteRegistration reread_registration(&reread_suite);

} // namespace

} // namespace vtest_suite
