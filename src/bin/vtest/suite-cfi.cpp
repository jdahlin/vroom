/*
 * The cfi suite: unwind tables (-fasynchronous-unwind-tables, TODO.md CFI), the old
 * bench/vcc-cfi.py.  Every C file of src/test/vcc and src/test/gcc-torture/execute is compiled for
 * aarch64 Linux without and with the tables (a file that does not compile alone is dropped):
 *   - .text is byte for byte the same;
 *   - llvm-dwarfdump --eh-frame parses the object, with one FDE per function symbol (llvm-nm), each
 *     covering that function exactly;
 *   - a function with a frame ends at CFA = W29 + 16, W30 at CFA-8, W29 at CFA-16.
 * The suite needs llvm-dwarfdump and llvm-nm (collection drops it without them).
 */
#include "collect.h"
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

char *dwarfdump_command = nullptr;
char *nm_command = nullptr;

struct Function {
    uint64_t address = 0;
    uint64_t size = 0;
    bool seen = false;
};

bool cfi_verify(const char *base, const char *, char **detail)
{
    const char *plain = text_format("%s.obj", base);
    const char *tabled = text_format("%s.alt.obj", base);
    char *before = elf_section_digest(plain, ".text");
    char *after = elf_section_digest(tabled, ".text");
    if (!before || !after || strcmp(before, after)) {
        *detail = text_dup("unwind tables change .text");
        return false;
    }
    Array<Function> functions;
    char *nm = command_output(
        text_format("%s -S --defined-only '%s'", nm_command, tabled));
    for (char *line = nm; nm && *line;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        unsigned long long address = 0;
        unsigned long long size = 0;
        char type = 0;
        std::array<char, 2> name = {};
        if (sscanf(line, "%llx %llx %c %1s", &address, &size, &type,
                   name.data()) == 4 &&
            strchr("tTwW", type) && size) {
            /* (aliases share an address: one function) */
            Function *f = nullptr;
            for (int i = 0; i < functions.n; i++)
                if (functions[i].address == address)
                    f = &functions[i];
            if (!f) {
                f = &functions.add();
                f->address = address;
            }
            f->size = size;
        }
        if (!end)
            break;
        line = end + 1;
    }
    char *dump = command_output(
        text_format("%s --eh-frame '%s' 2>&1", dwarfdump_command, tabled));
    if (!dump) {
        *detail = text_dup("llvm-dwarfdump does not run");
        return false;
    }
    int fdes = 0;
    Function *current = nullptr;
    char *last_row = nullptr;
    int rows = 0;
    for (char *line = dump;;) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        unsigned long long address = 0;
        unsigned long long limit = 0;
        bool is_fde = sscanf(line, "%*x %*x %*x FDE cie=%*x pc=%llx...%llx",
                             &address, &limit) == 2;
        bool is_row = false;
        if (!is_fde) {
            const char *p = line;
            while (*p == ' ')
                p++;
            is_row = p != line && !strncmp(p, "0x", 2) && strstr(p, ": CFA=");
        }
        if (is_fde || !end) {
            if (current && rows > 1 &&
                !(last_row && !strncmp(last_row, "CFA=W29+16", 10) &&
                  strstr(last_row, "W29=[CFA-16]") &&
                  strstr(last_row, "W30=[CFA-8]"))) {
                *detail = text_format(
                    "FDE at %#llx ends at %s",
                    static_cast<unsigned long long>(current->address),
                    last_row);
                return false;
            }
            current = nullptr;
            last_row = nullptr;
            rows = 0;
        }
        if (is_fde) {
            fdes++;
            for (int i = 0; i < functions.n; i++)
                if (functions[i].address == address)
                    current = &functions[i];
            if (!current) {
                *detail =
                    text_format("an FDE at %#llx is no function", address);
                return false;
            }
            if (current->seen || current->size != limit - address) {
                *detail =
                    text_format("FDE at %#llx covers %#llx, the function %#llx",
                                address, limit - address,
                                static_cast<unsigned long long>(current->size));
                return false;
            }
            current->seen = true;
        } else if (is_row && current) {
            const char *colon = strstr(line, ": ");
            last_row = const_cast<char *>(colon + 2);
            rows++;
        }
        if (!end)
            break;
        line = end + 1;
    }
    if (fdes != functions.n) {
        *detail = text_format("%d FDEs for %d functions", fdes, functions.n);
        return false;
    }
    return true;
}

void collect_directory(const Host &h, const Options &o, Collected *out,
                       const char *label, const char *directory)
{
    char **names = nullptr;
    int n = directory_names(directory, ".c", &names);
    for (int i = 0; i < n; i++) {
        char *path = text_format("%s/%s", directory, names[i]);
        Case &c = case_add(out, "cfi", text_format("%s/%s", label, names[i]),
                           path, o, true);
        c.cwd = text_dup(directory);
        for (char *q = c.id; *q; q++)
            if (*q == '/' || *q == '.')
                *q = '_';
        Array<char *> argv;
        for (const char *a : {"v++", "--target=aarch64-linux-gnu", "-w",
                              "-ffreestanding", "-I"})
            argv.add() = text_dup(a);
        argv.add() = text_format("%s/src/test/rt/include", h.source_root);
        Array<char *> tabled;
        for (int k = 0; k < argv.n; k++)
            tabled.add() = argv[k];
        tabled.add() = text_dup("-fasynchronous-unwind-tables");
        for (Array<char *> *list : {&argv, &tabled}) {
            list->add() = text_dup("-c");
            list->add() = text_dup(names[i]);
            list->add() = text_dup("-o");
        }
        argv.add() = text_dup("@OBJECT@");
        tabled.add() = text_dup("@ALT_OBJECT@");
        Probe &plain = probe_add(&c, argv.v, argv.n, nullptr);
        plain.skip_if_fails = true;
        Probe &with = probe_add(&c, tabled.v, tabled.n, nullptr);
        with.verify = cfi_verify;
    }
}

void collect_cfi(const Host &h, const Options &o, Collected *out)
{
    dwarfdump_command = tool_path("llvm-dwarfdump");
    nm_command = tool_path("llvm-nm");
    if (!dwarfdump_command || !nm_command)
        return;
    collect_directory(h, o, out, "vcc",
                      text_format("%s/src/test/vcc", h.source_root));
    collect_directory(
        h, o, out, "gcc-torture",
        text_format("%s/src/test/gcc-torture/execute", h.source_root));
}

Suite cfi_suite = {.name = "cfi",
                   .about =
                       "unwind tables: one FDE per function, .text unchanged, "
                       "the frame record (needs llvm-dwarfdump)",
                   .collect = collect_cfi,
                   .snapshot = true};
SuiteRegistration cfi_registration(&cfi_suite);

} // namespace

} // namespace vtest_suite
