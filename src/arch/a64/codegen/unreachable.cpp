/* arm64 flow classification and debug adapter for shared unreachable-record cleanup. */
module;

#include <stddef.h>
#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

struct A64UnreachableDebug {
    CodegenContext *context;
    uint32_t cursor;
};

static void a64_unreachable_remap(void *ctx, uint32_t old, uint32_t next)
{
    auto *d = static_cast<A64UnreachableDebug *>(ctx);

    codegen_debug_rows_remap(d->context, &d->cursor, old, next);
}

void a64_unreachable_remove(CodegenContext *e)
{
    /* Every understood ordinary record is explicit. New opcodes default
	 * to entry barriers, as do raw text and encoded instructions. BRK is
	 * resumable (__debugtrap and __arm_trap), so it does not end a region.
	 */
#define A64_NEXT(op)                                                           \
    {                                                                          \
        op, RecordFlowNext                                                     \
    }
    static constexpr auto flow = common::indexed_table<uint8_t, A64OpStf + 1>({
        {A64OpB, RecordFlowStop},    {A64OpRet, RecordFlowStop},
        {A64OpTail, RecordFlowStop}, A64_NEXT(A64OpAdd),
        A64_NEXT(A64OpSub),          A64_NEXT(A64OpAdds),
        A64_NEXT(A64OpSubs),         A64_NEXT(A64OpAnd),
        A64_NEXT(A64OpOrr),          A64_NEXT(A64OpEor),
        A64_NEXT(A64OpAnds),         A64_NEXT(A64OpBic),
        A64_NEXT(A64OpOrn),          A64_NEXT(A64OpEon),
        A64_NEXT(A64OpBics),         A64_NEXT(A64OpAdc),
        A64_NEXT(A64OpSbc),          A64_NEXT(A64OpAdcs),
        A64_NEXT(A64OpSbcs),         A64_NEXT(A64OpAddi),
        A64_NEXT(A64OpSubi),         A64_NEXT(A64OpAddsi),
        A64_NEXT(A64OpSubsi),        A64_NEXT(A64OpAndi),
        A64_NEXT(A64OpOrri),         A64_NEXT(A64OpEori),
        A64_NEXT(A64OpAndsi),        A64_NEXT(A64OpMovi),
        A64_NEXT(A64OpMov),          A64_NEXT(A64OpMadd),
        A64_NEXT(A64OpMsub),         A64_NEXT(A64OpSmaddl),
        A64_NEXT(A64OpUmaddl),       A64_NEXT(A64OpSdiv),
        A64_NEXT(A64OpUdiv),         A64_NEXT(A64OpSmulh),
        A64_NEXT(A64OpUmulh),        A64_NEXT(A64OpLslv),
        A64_NEXT(A64OpLsrv),         A64_NEXT(A64OpAsrv),
        A64_NEXT(A64OpSbfm),         A64_NEXT(A64OpUbfm),
        A64_NEXT(A64OpBfm),          A64_NEXT(A64OpCsel),
        A64_NEXT(A64OpCsinc),        A64_NEXT(A64OpCsinv),
        A64_NEXT(A64OpCsneg),        A64_NEXT(A64OpClz),
        A64_NEXT(A64OpCls),          A64_NEXT(A64OpRbit),
        A64_NEXT(A64OpRev),          A64_NEXT(A64OpRev16),
        A64_NEXT(A64OpRev32),        A64_NEXT(A64OpLd),
        A64_NEXT(A64OpSt),           A64_NEXT(A64OpLdx),
        A64_NEXT(A64OpStx),          A64_NEXT(A64OpLdp),
        A64_NEXT(A64OpStp),          A64_NEXT(A64OpAdrp),
        A64_NEXT(A64OpAddlo),        A64_NEXT(A64OpLdlo),
        A64_NEXT(A64OpStlo),         A64_NEXT(A64OpLdgot),
        A64_NEXT(A64OpAdr),          A64_NEXT(A64OpBc),
        A64_NEXT(A64OpCbz),          A64_NEXT(A64OpCbnz),
        A64_NEXT(A64OpTbz),          A64_NEXT(A64OpTbnz),
        A64_NEXT(A64OpBl),           A64_NEXT(A64OpBlr),
        A64_NEXT(A64OpBrk),          A64_NEXT(A64OpPrfm),
        A64_NEXT(A64OpMrs),          A64_NEXT(IMovsp),
        A64_NEXT(A64OpNop),          A64_NEXT(A64OpTlv),
        A64_NEXT(A64OpLdf),          A64_NEXT(A64OpStf),
    });
#undef A64_NEXT
    A64UnreachableDebug d = {.context = e, .cursor = 0};

    void (*remap)(void *, uint32_t, uint32_t) = nullptr;
    if (!e->debug_rows.empty()) {
        remap = a64_unreachable_remap;
    } else {
        remap = nullptr;
    }
    e->record_count = record_unreachable_remove(
        e->records, e->record_count, sizeof(A64Record),
        offsetof(A64Record, opcode), flow.data(), flow.size(), remap, &d);
}
} // namespace codegen

} // extern "C++"
