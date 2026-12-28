/*
 * The vas-obj-wasm suite: whole-object parity of the WebAssembly assembler with clang -c
 * (src/test/vas-obj/wasm32-*.s and wasm64-*.s).  Each source is assembled in this process
 * (wasm::assemble_with) for wasm32 or wasm64 by its name's prefix, for the emscripten triple
 * unless the name has "-unknown-"; NAME.s.object holds clang's object's SHA-256 and size
 * (`clang --target=wasm32-unknown-emscripten -c NAME.s`), or `failed` for a source that must
 * be refused.
 */
#include "arch/wasm/as/wasmas.h"
#include "check.h"
#include "collect.h"
#include "collector.h"
#include "common/digest.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

Host suite_host;

char *judge(void *, const Instance &instance)
{
    const char *name = instance.id;
    char *path =
        text_format("%s/src/test/vas-obj/%s", suite_host.source_root, name);
    size_t length = 0;
    char *text = file_text(path, &length);
    size_t expect_length = 0;
    char *expect = file_text(text_format("%s.object", path), &expect_length);
    if (!text || !expect)
        return error("the source or its .object is missing");
    wasm::AssembleOptions options = {};
    options.wasm32 = !strncmp(name, "wasm32-", 7);
    options.emscripten = !strstr(name, "-unknown-");
    options.directory = /* of .incbin files */
        text_format("%s/src/test/vas-obj", suite_host.source_root);
    uint8_t *object = nullptr;
    size_t size = 0;
    std::array<char, 512> message = {};
    int status = wasm::assemble_with(text, length, options, &object, &size,
                                     message.data(), message.size());
    char *why = nullptr;
    if (!strncmp(expect, "failed", 6)) {
        if (!status)
            why = text_dup("assembled, but clang refuses it");
    } else if (status) {
        why = text_format("%s", message.data());
    } else {
        std::array<uint8_t, 32> digest = {};
        common::digest_sha256(object, size, digest.data());
        char *got = text_dup("sha256 ");
        for (uint8_t b : digest)
            got = text_format("%s%02x", got, b);
        got = text_format("%s %zu\n", got, size);
        if (strcmp(got, expect) != 0)
            why = text_format("expected %sgot      %s", expect, got);
    }
    free(object);
    return why;
}

int run_suite(const Host &h, const Options &o)
{
    suite_host = h;
    Collector collector;
    char *dir = text_format("%s/src/test/vas-obj", h.source_root);
    char **names = nullptr;
    int n = directory_names(dir, ".s", &names);
    for (int i = 0; i < n; i++)
        if (!strncmp(names[i], "wasm32-", 7) ||
            !strncmp(names[i], "wasm64-", 7))
            collector.test(names[i]);
    return collector_run("vas-obj-wasm", collector, judge, nullptr, o, false);
}

Suite vas_obj_wasm_suite = {
    .name = "vas-obj-wasm",
    .covers = "src/arch/wasm/as",
    .about = "WebAssembly assembler objects = clang's (SHA-256 checked in), "
             "src/test/vas-obj/wasm*.s",
    .run = run_suite};
SuiteRegistration vas_obj_wasm_registration(&vas_obj_wasm_suite);

} // namespace

} // namespace vtest_suite
