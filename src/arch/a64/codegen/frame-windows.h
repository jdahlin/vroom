/* frame-windows.h: a function's frame as frame-windows.cpp writes it. */
#pragma once

#include <cstdint>

#include "common/buffer.h"

namespace codegen
{

struct A64WindowsFrame {
    /* the general registers saved, in memory order */
    const int *saved = nullptr;
    int saved_count = 0;
    /* pairs of vector registers saved below them, of vector_bytes (8 or 16)
       each, from first_vector on */
    int vector_pairs = 0;
    int vector_bytes = 8;
    int first_vector = 8;
    /* of all the saves, a multiple of 16 */
    int32_t save_bytes = 0;
    /* the register words of a variadic function, above the frame record */
    int32_t variadic_bytes = 0;
    /* locals and outgoing arguments */
    int64_t local_bytes = 0;
    uint32_t alignment = 16;
    /* no frame record: the saves in frame_size bytes below the caller's sp */
    bool is_stack_pointer_leaf = false;
    int64_t frame_size = 0;
    /* sp is below x29 in the body */
    bool moves_stack_pointer = false;
};

/* with .seh_endprologue */
VPRIV void a64_windows_prologue_append(common::Buffer *b,
                                       const A64WindowsFrame &frame);
/* .seh_startepilogue to .seh_endepilogue; the return follows */
VPRIV void a64_windows_epilogue_append(common::Buffer *b,
                                       const A64WindowsFrame &frame);

} // namespace codegen
