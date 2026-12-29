/*
 * function-data.cpp: the constant words that a function's `data` instructions have (vir/pass/switch-values.cpp's
 * tables), as one object behind the function, in its chunk.
 *
 * The object is named by the function's symbol: one name a function, whatever thread emits it, and a table is an
 * offset in it.  function_data_queue (codegen/vir/pipeline.cpp, behind the passes) leaves it with the
 * context, the target's function end writes it, and a function that is tried again queues its own anew.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {
namespace codegen
{

void function_data_queue(CodegenContext *e, uint32_t symbol,
                         const uint32_t *words, uint32_t count)
{
    e->function_data_symbol = symbol;
    e->function_data.clear();
    for (uint32_t i = 0; i < count; i++)
        e->function_data.push_back(words[i]);
}

void function_data_emit(CodegenContext *e)
{
    const uint32_t reference =
        reference_make(CodegenReferenceTable, e->function_data_symbol);
    const size_t length = size_t{e->function_data.size()} * 4;

    if (!length)
        return;
    size_t item = codegen_item_open(e, CodegenItemText);
    if (target_is_wasm(e->compile_context))
        common::buffer_format_append(
            &e->out, "\t.section\t.rodata..Lswitch.values.%u,\"\",@\n",
            e->function_data_symbol);
    else if (target_is_windows(e->compile_context))
        common::vtext_string_append(&e->out, "\t.section\t.rdata,\"dr\"\n");
    else
        common::vtext_string_append(&e->out,
                                    "\t.section\t.rodata,\"a\",@progbits\n");
    common::vtext_string_append(&e->out, "\t.p2align\t3\n");
    codegen_item_close(e, item);
    if (codegen_context_is_direct(e)) {
        item = codegen_item_open(e, CodegenItemLabel);
        memcpy(codegen_item_room_need(e, 4), &reference, 4);
        codegen_item_close(e, item);
        item = codegen_item_open(e, CodegenItemBytes);
        void *room = codegen_item_room_need(e, length);
        memcpy(room, e->function_data.data(), length);
        codegen_item_close(e, item);
    } else {
        codegen_reference_name_append(e->compile_context, &e->out, reference);
        common::vtext_string_append(&e->out, ":\n");
        for (const uint32_t word : e->function_data)
            common::buffer_format_append(&e->out, "\t.long\t0x%x\n", word);
        if (target_is_wasm(e->compile_context)) {
            common::vtext_string_append(&e->out, "\t.size\t");
            codegen_reference_name_append(e->compile_context, &e->out,
                                          reference);
            common::buffer_format_append(&e->out, ", %zu\n", length);
        }
    }
    e->function_data.clear();
}

} // namespace codegen
} // extern "C++"
