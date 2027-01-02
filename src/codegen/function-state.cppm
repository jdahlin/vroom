/*
 * function-state.cppm: what a target's lowering of one function and the printer after it share: the frame, the labels
 * and, on x86-64, the exception table's call sites.
 */
module;

#include <stdint.h>

module codegen:function;

import :internal;

extern "C++" {
namespace codegen
{

struct FunctionState {
    uint32_t function_symbol{};
    int64_t frame_offset{}; /* bytes of locals below the frame base so far */
    uint32_t frame_alignment{};
    uint32_t label_count{}; /* local labels handed out in this function (1..) */
    /* -fstack-protector*: the canary's slot (made first: above every local), and whether this
       function needs it (vir::needs_canary) */
    int32_t canary{};
    bool stack_pointer_needed{};
    /* C++ exceptions (options->eh): this function has a table.  Each call's bounds and the landing pad's block
       behind it (0: none), marks .Lvcceh<fn>_<n> (X64OpEhmark); per block its pad's mark and its call sites'
       action */
    bool has_exception_table{};
    struct CallSite {
        uint32_t start, end, pad_block;
    };
    common::vector<CallSite> call_sites;
    uint32_t eh_marks{};
    common::vector<uint32_t> eh_pad, eh_action;
    CodegenEhLsda eh_lsda{}; /* the catch types and actions (eh-table.cpp) */
    /* the printer: per mark, written (a pass may delete a call) */
    uint8_t *eh_seen{};
};

} // namespace codegen
} // extern "C++"
