/*
 * The WebAssembly assembler's interface: LLVM's wasm `.s` text in, a
 * relocatable wasm object out, the bytes clang -c writes for the same text
 * (the model is arch/wasm/as/was.h, internal; the writer is
 * platform/wasm/wasm.cpp).
 *
 * Callers are the code generator (its text for -c), vasm and the tests.
 */
#ifndef VCC_WASMAS_H
#define VCC_WASMAS_H

#include <stddef.h>
#include <stdint.h>

namespace wasm
{

/* what the triple says beyond the text */
struct AssembleOptions {
    bool wasm32 = false;
    /* an emscripten triple: a no-strip symbol is exported too (LLVM's writer) */
    bool emscripten = true;
    /* neither reference-types nor call-indirect-overlong: call_indirect's table
       is a zero byte, not a relocation */
    bool mvp_call_indirect = false;
    /* -g on an assembly file is not supported: .file/.loc of the text are */
    const char *file_name = "";
    /* of a relative .incbin path; null: the process's */
    const char *directory = nullptr;
};

/* Assemble LLVM wasm `.s` text into a relocatable wasm object in *out
   (malloc'ed bytes, the caller frees), for wasm32 or wasm64 of an emscripten
   triple.  Returns 0, or -1 with a message in err. */
int assemble(const char *text, size_t len, bool wasm32, uint8_t **out,
             size_t *outlen, char *err, size_t errcap);

/* the same with every option */
int assemble_with(const char *text, size_t len, const AssembleOptions &options,
                  uint8_t **out, size_t *outlen, char *err, size_t errcap);

} // namespace wasm
#endif
