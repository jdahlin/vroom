/*
 * vtest --gen intrinsics [--check]: the headers of the intrinsics, from their tables: src/headers/x86 from
 * x86-intrinsics.txt, arm_neon.h and arm_acle.h from arm-intrinsics.txt.
 */
#include "source-check.h"
#include "intrinsic-table.h"
#include <stdio.h>
#include <string.h>

namespace vtest_check
{

namespace
{

/* 0, 1: out of date (`c.check`), 2: an error */
int run_table(Context &c, const char *name, const char *directory, bool arm)
{
    char *text = vtest_suite::file_text(
        c.path(vtest_suite::text_format("src/headers/%s", name)), nullptr);
    vtest_suite::IntrinsicTable table;
    table.arm = arm;
    if (!text) {
        c.print("no src/headers/%s", name);
        return 2;
    }
    if (const char *why = vtest_suite::intrinsic_table_read(text, &table)) {
        c.print("src/headers/%s: %s", name, why);
        return 2;
    }
    int old = 0;
    for (const vtest_suite::IntrinsicHeader &header : table.headers) {
        const char *made = vtest_suite::intrinsic_header_text(table, header);
        const char *file =
            vtest_suite::text_format("%s/%s", directory, header.name);
        char *path = c.path(file);
        const char *current = vtest_suite::file_text(path, nullptr);
        if (current && !strcmp(current, made))
            continue;
        if (c.check) {
            c.print("%s is out of date: run vtest --gen intrinsics", file);
            old = 1;
            continue;
        }
        FILE *f = fopen(path, "w");
        if (!f)
            return 2;
        fputs(made, f);
        fclose(f);
    }
    return old;
}

int run_intrinsics(Context &c)
{
    const int x86 =
        run_table(c, "x86-intrinsics.txt", "src/headers/x86", false);
    const int arm = run_table(c, "arm-intrinsics.txt", "src/headers", true);
    return x86 > arm ? x86 : arm;
}

Check gen_intrinsics = {
    .name = "gen-intrinsics",
    .about = "src/headers: the intrinsics of x86 and arm64, from their tables",
    .run = run_intrinsics,
    .in_all = false};
CheckRegistration gen_intrinsics_registration(&gen_intrinsics);

} // namespace

} // namespace vtest_check
