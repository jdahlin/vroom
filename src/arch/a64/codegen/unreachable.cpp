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
    static constexpr auto flow = common::indexed_table<uint8_t, A64OpStf + 1>({
        {A64OpB, RecordFlowStop},      {A64OpRet, RecordFlowStop},
        {A64OpTail, RecordFlowStop},   {A64OpAdd, RecordFlowNext},
        {A64OpSub, RecordFlowNext},    {A64OpAdds, RecordFlowNext},
        {A64OpSubs, RecordFlowNext},   {A64OpAnd, RecordFlowNext},
        {A64OpOrr, RecordFlowNext},    {A64OpEor, RecordFlowNext},
        {A64OpAnds, RecordFlowNext},   {A64OpBic, RecordFlowNext},
        {A64OpOrn, RecordFlowNext},    {A64OpAdc, RecordFlowNext},
        {A64OpSbc, RecordFlowNext},    {A64OpAdcs, RecordFlowNext},
        {A64OpSbcs, RecordFlowNext},   {A64OpAddi, RecordFlowNext},
        {A64OpSubi, RecordFlowNext},   {A64OpAddsi, RecordFlowNext},
        {A64OpSubsi, RecordFlowNext},  {A64OpAndi, RecordFlowNext},
        {A64OpOrri, RecordFlowNext},   {A64OpEori, RecordFlowNext},
        {A64OpAndsi, RecordFlowNext},  {A64OpMovi, RecordFlowNext},
        {A64OpMov, RecordFlowNext},    {A64OpMadd, RecordFlowNext},
        {A64OpMsub, RecordFlowNext},   {A64OpSmaddl, RecordFlowNext},
        {A64OpUmaddl, RecordFlowNext}, {A64OpSdiv, RecordFlowNext},
        {A64OpUdiv, RecordFlowNext},   {A64OpSmulh, RecordFlowNext},
        {A64OpUmulh, RecordFlowNext},  {A64OpLslv, RecordFlowNext},
        {A64OpLsrv, RecordFlowNext},   {A64OpAsrv, RecordFlowNext},
        {A64OpSbfm, RecordFlowNext},   {A64OpUbfm, RecordFlowNext},
        {A64OpBfm, RecordFlowNext},    {A64OpCsel, RecordFlowNext},
        {A64OpCsinc, RecordFlowNext},  {A64OpCsinv, RecordFlowNext},
        {A64OpCsneg, RecordFlowNext},  {A64OpClz, RecordFlowNext},
        {A64OpCls, RecordFlowNext},    {A64OpRbit, RecordFlowNext},
        {A64OpRev, RecordFlowNext},    {A64OpRev16, RecordFlowNext},
        {A64OpRev32, RecordFlowNext},  {A64OpLd, RecordFlowNext},
        {A64OpSt, RecordFlowNext},     {A64OpLdx, RecordFlowNext},
        {A64OpStx, RecordFlowNext},    {A64OpLdp, RecordFlowNext},
        {A64OpStp, RecordFlowNext},    {A64OpAdrp, RecordFlowNext},
        {A64OpAddlo, RecordFlowNext},  {A64OpLdlo, RecordFlowNext},
        {A64OpStlo, RecordFlowNext},   {A64OpLdgot, RecordFlowNext},
        {A64OpAdr, RecordFlowNext},    {A64OpBc, RecordFlowNext},
        {A64OpCbz, RecordFlowNext},    {A64OpCbnz, RecordFlowNext},
        {A64OpTbz, RecordFlowNext},    {A64OpTbnz, RecordFlowNext},
        {A64OpBl, RecordFlowNext},     {A64OpBlr, RecordFlowNext},
        {A64OpBrk, RecordFlowNext},    {A64OpPrfm, RecordFlowNext},
        {A64OpMrs, RecordFlowNext},    {IMovsp, RecordFlowNext},
        {A64OpNop, RecordFlowNext},    {A64OpTlv, RecordFlowNext},
        {A64OpLdf, RecordFlowNext},    {A64OpStf, RecordFlowNext},
    });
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
