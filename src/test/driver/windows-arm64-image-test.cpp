/*
 * windows-arm64-image-test.cpp: an arm64 Windows DLL, its import library and a program that calls it,
 * assembled by v++ and linked by vlink in this process, for the directory it is given.  The program is not
 * run: its relocated instructions, import thunk and .pdata are followed through the image.
 */
#include <array>
#include <stdio.h>

#include "common/bytes.h"
#include "../../bin/v++/in-process.h"
#include "ld/ld.h"
#include "port/fd.h"
#include "port/path.h"
#include "../common/check.h"

namespace
{

const char *directory;

FILE *open_here(const char *name, const char *mode)
{
    std::array<char, 4096> path{};

    snprintf(path.data(), path.size(), "%s/%s", directory, name);
    return fopen(path.data(), mode);
}

void write_text(const char *name, const char *text)
{
    FILE *f = open_here(name, "wb");

    if (!f) {
        CHECK(!"the test's directory can be written");
        return;
    }
    fputs(text, f);
    fclose(f);
}

template <size_t N>
std::array<char *, N + 2> arguments(char *program, const char *const (&words)[N])
{
    std::array<char *, N + 2> argv{};

    argv[0] = program;
    for (size_t i = 0; i < N; i++)
        argv[i + 1] = const_cast<char *>(words[i]); // const_cast: the tools only read their arguments
    return argv;
}

template <size_t N> int compile(const char *const (&words)[N])
{
    std::array<const char *, N + 1> argv{"vcc"};

    for (size_t i = 0; i < N; i++)
        argv[i + 1] = words[i];
    return vxx::words_run(static_cast<int>(argv.size()), argv.data(),
                          {.directory = directory});
}

template <size_t N> int link_here(const char *const (&words)[N])
{
    std::array<char, 6> name{"vlink"};
    auto argv = arguments(name.data(), words);
    const port::Directory here(directory);

    return ld::ld_main(static_cast<int>(N) + 1, argv.data(), here.dir(), stderr, stdout);
}

/* a linked PE image, read by address */
class Image
{
  public:
    explicit Image(const char *path)
    {
        if (FILE *f = open_here(path, "rb")) {
            size = fread(bytes.data(), 1, bytes.size(), f);
            fclose(f);
        }
        if (size > 64)
            header = common::vbytes_load_u32(&bytes[60]);
        CHECK(header && header + 264 < size);
    }
    [[nodiscard]] uint16_t machine() const
    {
        return common::vbytes_load_u16(&bytes[header + 4]);
    }
    [[nodiscard]] uint32_t entry() const
    {
        return common::vbytes_load_u32(&bytes[header + 40]);
    }
    /* data directory `n`: its address, its size */
    [[nodiscard]] std::array<uint32_t, 2> table(uint32_t n) const
    {
        const uint8_t *at = &bytes[header + 136 + 8 * size_t{n}];
        return {common::vbytes_load_u32(at), common::vbytes_load_u32(at + 4)};
    }
    /* the word at an address, 0 outside every section */
    [[nodiscard]] uint32_t word(uint32_t address) const
    {
        const uint32_t sections = common::vbytes_load_u16(&bytes[header + 6]);
        for (uint32_t i = 0; i < sections; i++) {
            const uint8_t *s = &bytes[header + 264 + 40 * size_t{i}];
            const uint32_t from = common::vbytes_load_u32(s + 12);
            const uint32_t length = common::vbytes_load_u32(s + 16);
            const size_t at = common::vbytes_load_u32(s + 20) + size_t{address} - from;
            if (address >= from && address - from < length && at + 4 <= size)
                return common::vbytes_load_u32(&bytes[at]);
        }
        return 0;
    }
    /* what adrp at `address` and the add or 8-byte load after it name */
    [[nodiscard]] uint32_t page_and_offset(uint32_t address, bool load) const
    {
        const uint32_t page = word(address), low = word(address + 4);
        CHECK((page & 0x9f000000) == 0x90000000);
        uint32_t offset = low >> 10 & 0xfff;
        if (load)
            offset *= 8;
        const uint32_t pages = (page >> 29 & 3) | (page >> 3 & 0x1ffffc);
        return (address & ~0xfffU) + (pages << 12) + offset;
    }

  private:
    std::array<uint8_t, 1 << 16> bytes{};
    size_t size = 0, header = 0;
};

/* vlink for arm64 Windows: an import library's thunk, the relocations of
   code, a thread-local offset, and .pdata in the order of the functions */
void image_linked()
{
    constexpr const char *target = "--target=aarch64-pc-windows-msvc";
    write_text("d.s", "\t.globl\tprovided\nprovided:\n\tret\n");
    CHECK(compile({target, "-c", "d.s", "-o", "x.o"}) == 0);
    CHECK(link_here({"/nologo", "/dll", "/noentry", "/machine:arm64", "/export:provided", "/implib:d.lib",
                     "/out:d.dll", "x.o"}) == 0);
    write_text("e.s", "\t.text\n\t.globl\tstart\nstart:\n"
                      "\t.seh_proc start\n"
                      "\tstp\tx29, x30, [sp, #-16]!\n\t.seh_save_fplr_x 16\n\t.seh_endprologue\n"
                      "\tbl\tprovided\n"
                      "\tadrp\tx0, value+16\n\tadd\tx0, x0, :lo12:value+16\n"
                      "\tadrp\tx0, value+16\n\tldr\tx0, [x0, :lo12:value+16]\n"
                      "\tadd\tx0, x0, :secrel_hi12:local\n\tadd\tx0, x0, :secrel_lo12:local\n"
                      "\tret\n\t.seh_endproc\n"
                      "\t.section\t.data,\"dw\"\n\t.p2align\t3\n\t.globl\tvalue\n"
                      "value:\t.xword\t1, 2, 0x11223344\n"
                      "\t.section\t.tls$,\"dw\"\n\t.word\t0\n\t.globl\tlocal\nlocal:\t.word\t5\n");
    CHECK(compile({target, "-c", "e.s", "-o", "x.o"}) == 0);
    CHECK(link_here({"/nologo", "/entry:start", "/subsystem:console", "/out:e.exe", "x.o", "d.lib"}) == 0);
    const Image image("e.exe");
    CHECK(image.machine() == 0xaa64);
    const uint32_t call = image.entry() + 4;
    const uint32_t thunk = call + ((image.word(call) & 0x3ffffff) << 2);
    CHECK(image.word(call) >> 26 == 0x25);
    CHECK(image.word(thunk + 8) == 0xd61f0200); /* br x16 */
    const std::array<uint32_t, 2> addresses = image.table(12);
    CHECK(addresses[0] && image.page_and_offset(thunk, true) == addresses[0]);
    const uint32_t value = image.page_and_offset(call + 4, false);
    CHECK(image.word(value) == 0x11223344);
    CHECK(image.page_and_offset(call + 12, true) == value);
    CHECK((image.word(call + 20) >> 10 & 0xfff) == 0);
    CHECK((image.word(call + 24) >> 10 & 0xfff) == 4);
    const std::array<uint32_t, 2> functions = image.table(3);
    CHECK(functions[1] == 8 && image.word(functions[0]) == image.entry());
    /* (9 instructions, version 0) */
    CHECK((image.word(image.word(functions[0] + 4)) & 0xfffff) == 9);
    /* an x64 object is refused */
    CHECK(compile({"--target=x86_64-pc-windows-msvc", "-c", "d.s", "-o", "x.o"}) == 0);
    CHECK(link_here({"/nologo", "/machine:arm64", "/noentry", "/dll", "/out:e.exe", "x.o"}) != 0);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: windows-arm64-image-test DIRECTORY\n");
        return 2;
    }
    directory = argv[1];
    port::path_make_directory(directory); /* (it may be there) */
    image_linked();
    return check_failures != 0;
}
