/*
 * vtest --gen x86-headers [--check]: src/headers/x86's intrinsics from their table
 * (src/headers/x86-intrinsics.txt).
 */
#include "source-check.h"
#include "x86-table.h"
#include <stdio.h>
#include <string.h>

namespace vtest_check
{

namespace
{

int run_x86_headers(Context &c)
{
    char *text = vtest_suite::file_text(
        c.path("src/headers/x86-intrinsics.txt"), nullptr);
    vtest_suite::X86Table table;
    if (!text) {
        c.print("no src/headers/x86-intrinsics.txt");
        return 2;
    }
    if (const char *why = vtest_suite::x86_table_read(text, &table)) {
        c.print("src/headers/x86-intrinsics.txt: %s", why);
        return 2;
    }
    int old = 0;
    for (const vtest_suite::X86Header &header : table.headers) {
        const char *made = vtest_suite::x86_header_text(table, header);
        char *path =
            c.path(vtest_suite::text_format("src/headers/x86/%s", header.name));
        const char *current = vtest_suite::file_text(path, nullptr);
        if (current && !strcmp(current, made))
            continue;
        if (c.check) {
            c.print("src/headers/x86/%s is out of date: run vtest --gen "
                    "x86-headers",
                    header.name);
            old++;
            continue;
        }
        FILE *f = fopen(path, "w");
        if (!f)
            return 2;
        fputs(made, f);
        fclose(f);
    }
    return old != 0;
}

Check gen_x86_headers = {
    .name = "gen-x86-headers",
    .about = "src/headers/x86: the intrinsics, from x86-intrinsics.txt",
    .run = run_x86_headers,
    .in_all = false};
CheckRegistration gen_x86_headers_registration(&gen_x86_headers);

} // namespace

} // namespace vtest_check
