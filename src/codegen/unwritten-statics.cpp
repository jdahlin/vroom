/*
 * unwritten-statics.cpp: the static variables that nothing writes, whose loads are their initial value
 * (vir::SimplifyHost::constant_data).
 *
 *     static float *a = g.a;                 every use of a is g.a: an address that alias analysis
 *     ... a[i] ... (nothing assigns a)       knows, where the pointer could have been anything
 *
 * As LLVM's GlobalOpt.  So is a const scalar defined with an initializer, static or not, or a const record
 * of one (codegen_sole_member_find).  Another
 * variable qualifies when it is internal to the unit, defined here, a scalar,
 * not volatile, atomic or thread-local, has no section (whose contents others may patch), alias or
 * `used` attribute, and everywhere in the unit is only read: no assignment, ++ or --, address taken,
 * asm operand or va_list.  The whole unit is scanned once, before the workers start, as
 * codegen_function_once_flags does it: the C front end's nodes, and the functions that a front end
 * built as VIR, where anything but the address of a plain load counts as a write.  Nodes of functions
 * never emitted count too: that only errs towards "written".
 */
module;

#include <stdint.h>
#include <stdlib.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

namespace
{

struct Scan {
    cc::Unit *c;
    uint8_t *written;

    void symbol(uint32_t s) const
    {
        if (s < codegen_symbol_count(c))
            written[codegen_symbol_canonical(c, s)] = 1;
    }
    void lvalue(uint32_t n) const;
    void node(const cc::Node &x) const;
    void function(vir::Function *f) const;
};

/* the object that n names is written, or its address goes somewhere */
void Scan::lvalue(uint32_t n) const
{
    while (n) {
        const cc::Node &x = c->nodes[n];

        if (x.op == cc::AstNodeKind::Variable) {
            symbol(x.a);
            return;
        }
        if (x.op == cc::AstNodeKind::Comma)
            n = x.b;
        else if (x.op == cc::AstNodeKind::Cast ||
                 x.op == cc::AstNodeKind::PreIncrement ||
                 x.op == cc::AstNodeKind::PreDecrement ||
                 x.op == cc::AstNodeKind::Assign ||
                 x.op == cc::AstNodeKind::Member)
            n = x.a;
        else
            return;
    }
}

void Scan::node(const cc::Node &x) const
{
    switch (x.op) {
    case cc::AstNodeKind::Address:
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
    case cc::AstNodeKind::PostIncrement:
    case cc::AstNodeKind::PostDecrement:
    case cc::AstNodeKind::Assign:
    case cc::AstNodeKind::CallInto:
    case cc::AstNodeKind::VaArg:
        lvalue(x.a);
        break;
    case cc::AstNodeKind::Cast:
        if (x.cast_kind() == cc::AstCastKind::ArrayDecay ||
            x.cast_kind() == cc::AstCastKind::BitCast ||
            x.cast_kind() == cc::AstCastKind::VectorAddress)
            lvalue(x.a);
        break;
    case cc::AstNodeKind::Builtin:
        if (x.builtin_id() == cc::BuiltinId::VaStart ||
            x.builtin_id() == cc::BuiltinId::VaCopy ||
            x.builtin_id() == cc::BuiltinId::VaEnd)
            for (const uint32_t argument : common::vspan(&c->lists[x.b], x.c))
                lvalue(argument);
        break;
    case cc::AstNodeKind::Asm: {
        const cc::AstAsmStatement &statement = c->asms[x.a];
        for (uint32_t i = 0; i < statement.nout + statement.nin; i++)
            lvalue(statement.ops[i].expr);
        break;
    }
    default:
        break;
    }
}

void Scan::function(vir::Function *f) const
{
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn &in = f->insns[v];
        const bool reads = in.op == vir::Op::Load && !vir::is_volatile(in);

        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
            const vir::Insn &from = f->insns[*o];

            if (from.op == vir::Op::Symaddr && !(reads && *o == in.a) &&
                reference_kind(from.a) == CodegenReferenceSymbol)
                symbol(reference_index(from.a));
        }
    }
}

/* a variable whose initial value the simplifier can give: a scalar, or a record of one that its initializer
   says all of (`type`, the scalar's) */
bool is_plain_scalar(cc::Unit *c, const SymbolInfo &y,
                     cc::AstQualifiedType type)
{
    const cc::AstTypeKind kind = ast_type_kind(c, type);

    return y.kind == cc::AstSymbolKind::Variable &&
           !(y.flags & (cc::AstSymbolFlagThread | cc::AstSymbolFlagWeak |
                        cc::AstSymbolFlagLinkonce)) &&
           !y.attributes->section && !y.attributes->alias &&
           !(cc::ast_type_qualifiers(y.type) & cc::AstQualifierVolatile) &&
           !(ast_type(c, y.type)->flags & cc::AstTypeFlagAtomic) &&
           !(cc::ast_type_qualifiers(type) & cc::AstQualifierVolatile) &&
           !(ast_type(c, type)->flags & cc::AstTypeFlagAtomic) &&
           (codegen_type_is_integer(c, type) ||
            codegen_type_is_pointer(c, type) ||
            kind == cc::AstTypeKind::Float ||
            kind == cc::AstTypeKind::Double) &&
           codegen_type_size(c, y.type) <= 8;
}

bool could_qualify(cc::Unit *c, uint32_t s)
{
    const SymbolInfo y = SymbolInfo::of(c, s, false);

    return y.storage == cc::AstStorageClass::Static &&
           is_plain_scalar(c, y, y.type) && (y.raw || !c->from_ast_builder) &&
           !(y.flags & (cc::AstSymbolFlagAddressTaken |
                        cc::AstSymbolFlagAttributeUsed)) &&
           !y.attributes->used;
}

/* a const object of C's, defined here with an initializer (C++'s have their bytes,
   virbuild_is_constant_object): C11 6.7.3p6 lets nothing write it, whatever has its address */
bool is_constant(cc::Unit *c, uint32_t s)
{
    const SymbolInfo y = SymbolInfo::of(c, s, false);
    cc::AstQualifiedType type = y.type;
    uint32_t initializer = y.body;

    if (!y.body || y.kind != cc::AstSymbolKind::Variable)
        return false;
    codegen_sole_member_find(c, &type, &initializer);
    return !y.raw && !c->from_ast_builder && is_plain_scalar(c, y, type) &&
           !codegen_symbol_is_local_variable(c, s) &&
           (cc::ast_type_qualifiers(y.type) & cc::AstQualifierConst);
}

} // namespace

/* per symbol, whether its loads are its initial value; null: none is (or no memory) */
uint8_t *codegen_unwritten_statics(cc::Unit *c, const uint8_t *reached)
{
    const uint32_t count = codegen_symbol_count(c);
    uint32_t candidates = 0;

    for (uint32_t s = 1; s < count; s++)
        candidates += could_qualify(c, s) || is_constant(c, s);
    if (!candidates)
        return nullptr;
    auto *written = static_cast<uint8_t *>(calloc(count, 1));
    if (!written)
        return nullptr;
    const Scan scan = {.c = c, .written = written};
    for (uint32_t n = 1; n < c->nnode; n++)
        scan.node(c->nodes[n]);
    if (c->prebuilt_functions)
        for (uint32_t f = 0; f < c->prebuilt_functions->symbol_span(); f++)
            if (const vir::Function *g = c->prebuilt_functions->find(f);
                g && (!reached || reached[f]))
                scan.function(const_cast<vir::Function *>(g));
    for (uint32_t s = 1; s < count; s++) {
        const SymbolInfo y = SymbolInfo::of(c, s, false);

        /* (every declaration of a variable has to qualify) */
        if (y.kind == cc::AstSymbolKind::Variable && !could_qualify(c, s))
            scan.symbol(s);
        if (y.attributes->alias)
            scan.symbol(
                cc::symbol_global_find(c, c->strs[y.attributes->alias - 1].s));
        if (y.raw)
            for (const cc::RawRelocation &r :
                 common::vspan(y.raw->relocations, y.raw->relocation_count))
                if (reference_kind(r.reference) == CodegenReferenceSymbol)
                    scan.symbol(reference_index(r.reference));
    }
    /* now the opposite (the first declaration, canonical, has the lowest number) */
    for (uint32_t s = count; s-- > 1;)
        written[s] =
            is_constant(c, s) ||
            (!written[codegen_symbol_canonical(c, s)] && could_qualify(c, s));
    written[0] = 0;
    return written;
}

} // namespace codegen

} // extern "C++"
