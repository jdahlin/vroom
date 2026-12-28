/*
 * WebAssembly lowering: signatures, calls, a variadic function's arguments.
 *
 * A VIR signature (SPEC-vir.md 9) as a function type: a result in memory is
 * the first parameter, the result's address; a register group is one value
 * per piece, an integer piece an i32 when the group is one piece of up to 4
 * bytes; a memory group is the address of a copy the caller makes in its
 * outgoing area.  A variadic call stores its unnamed arguments in a buffer
 * in that area, each at its alignment (a memory group as its copy's
 * address), and passes the buffer's address last.
 */
#include "lowering-internal.h"

#include <string_view>
#include "codegen/gen.h"
#include "common/bytes.h"
#include "port/buffer-regions.h"

namespace codegen
{
namespace wasm
{

VPRIV char type_letter(const Lowering *lowering, vir::Type type)
{
    switch (type) {
    case vir::Type::I32:
        return 'i';
    case vir::Type::I64:
        return 'l';
    case vir::Type::F32:
        return 'f';
    case vir::Type::F64:
        return 'd';
    case vir::Type::Externref:
        return 'e';
    case vir::Type::Ptr: /* (wasm32 too: instructions.cpp, address_narrow) */
        return 'l';
    default:
        break;
    }
    /* (without simd128, or wider, a vector is in the frame: wide.cpp) */
    if (lowering->has_simd && vir::type_is_vector(type) &&
        type_wide_bytes(type) == 16)
        return 'v';
    return 0;
}

VPRIV const char *letter_name(char letter)
{
    switch (letter) {
    case 'i':
        return "i32";
    case 'l':
        return "i64";
    case 'f':
        return "f32";
    case 'd':
        return "f64";
    case 'e':
        return "externref";
    default:
        return "v128";
    }
}

/* a piece's letter; 0: a piece wider than 128 bits */
static char piece_letter_of(const uint32_t *group, uint32_t piece)
{
    switch (VIR_GROUP_CLASS(group[0], piece)) {
    case vir::VirClassInt:
        if (VIR_GROUP_PIECE_COUNT(group[0]) == 1 &&
            VIR_GROUP_SIZE(group[1]) <= 4)
            return 'i';
        return 'l';
    case vir::VirClassExternref:
        return 'e';
    case vir::VirClassF32:
        return 'f';
    case vir::VirClassF64:
        return 'd';
    case vir::VirClassV128:
        if (VIR_GROUP_FLAGS(group[0]) & vir::GROUP_SIMD)
            return 'v';
        return 'W';
    default:
        break;
    }
    return 0;
}

VPRIV char group_piece_letter(const Lowering *lowering, const uint32_t *group,
                              uint32_t piece)
{
    if (char letter = piece_letter_of(group, piece))
        return letter;
    // const_cast: fail() writes the reason and does not return
    fail(const_cast<Lowering *>(lowering), "a piece wider than 128 bits");
}

static bool group_is_unnamed(const uint32_t *group)
{
    return (VIR_GROUP_FLAGS(group[0]) & VIR_GROUP_UNNAMED) != 0;
}

/* the function type of VIR signature `words`; false: it has a piece no
   WebAssembly value holds */
static bool signature_letters(const uint32_t *words, bool is_32,
                              Signature *signature)
{
    const uint32_t count = VIR_SIGNATURE_GROUP_COUNT(words[0]);
    const bool variadic = VIR_SIGNATURE_IS_VARIADIC(words[0]);
    const char address = address_letter(is_32);
    const uint32_t *result = words + 1;

    signature->parameters.clear();
    signature->result = 0;
    if (VIR_GROUP_KIND(result[0]) == vir::VirGroupSret ||
        result_is_by_address(words)) {
        signature->parameters.push_back(address);
    } else if (VIR_GROUP_KIND(result[0]) == vir::VirGroupReg &&
               VIR_GROUP_PIECE_COUNT(result[0])) {
        signature->result = piece_letter_of(result, 0);
        if (!signature->result)
            return false;
    }
    for (uint32_t g = 0; g < count; g++) {
        const uint32_t *group = words + 3 + 2 * g;

        if (variadic && group_is_unnamed(group))
            continue;
        if (VIR_GROUP_KIND(group[0]) == vir::VirGroupMem) {
            signature->parameters.push_back(address);
            continue;
        }
        for (uint32_t piece = 0; piece < VIR_GROUP_PIECE_COUNT(group[0]);
             piece++) {
            char letter = piece_letter_of(group, piece);

            if (!letter)
                return false;
            if (letter == 'W') {
                signature->parameters.push_back('l');
                letter = 'l';
            }
            signature->parameters.push_back(letter);
        }
    }
    if (variadic)
        signature->parameters.push_back(address);
    return true;
}

VPRIV void signature_of_vir(Lowering *lowering, const uint32_t *words,
                            Signature *signature)
{
    if (!signature_letters(words, lowering->is_32, signature))
        fail(lowering, "a piece wider than 128 bits");
}

VPRIV bool result_is_by_address(const uint32_t *words)
{
    const uint32_t *result = words + 1;

    if (VIR_GROUP_KIND(result[0]) != vir::VirGroupReg)
        return false;
    return VIR_GROUP_PIECE_COUNT(result[0]) > 1 ||
           (VIR_GROUP_PIECE_COUNT(result[0]) == 1 &&
            VIR_GROUP_CLASS(result[0], 0) == vir::VirClassV128 &&
            !(VIR_GROUP_FLAGS(result[0]) & vir::GROUP_SIMD));
}

VPRIV void signature_append(common::Buffer *out, const Signature &signature)
{
    common::vtext_char_append(out, '(');
    for (uint32_t i = 0; i < signature.parameters.size(); i++) {
        if (i)
            common::vtext_string_append(out, ", ");
        common::vtext_string_append(out, letter_name(signature.parameters[i]));
    }
    common::vtext_string_append(out, ") -> (");
    if (signature.result)
        common::vtext_string_append(out, letter_name(signature.result));
    common::vtext_char_append(out, ')');
}

VPRIV bool signatures_equal(const Signature &a, const Signature &b)
{
    if (a.result != b.result || a.parameters.size() != b.parameters.size())
        return false;
    for (uint32_t i = 0; i < a.parameters.size(); i++)
        if (a.parameters[i] != b.parameters[i])
            return false;
    return true;
}

/* a function's names outside the module, where it has attributes for them:
   import_module, import_name, export_name */
VPRIV void outside_names_append(cc::Unit *c, common::Buffer *b,
                                uint32_t reference)
{
    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
        return;
    const Attrs *a =
        codegen_symbol_attributes(c, CODEGEN_REFERENCE_INDEX(reference));
    struct Named {
        const char *directive;
        uint32_t string;
    };
    for (const Named &one :
         {Named{.directive = ".import_module", .string = a->import_module},
          Named{.directive = ".import_name", .string = a->import_name},
          Named{.directive = ".export_name", .string = a->export_name}}) {
        if (!one.string)
            continue;
        common::vtext_char_append(b, '\t');
        common::vtext_string_append(b, one.directive);
        common::vtext_char_append(b, '\t');
        codegen_reference_name_append(c, b, reference);
        common::vtext_string_append(b, ", \"");
        common::vtext_string_append(b, c->strs[one.string - 1].s);
        common::vtext_string_append(b, "\"\n");
    }
}

/* the .functype line of a function the body names, once */
VPRIV void function_declare(Lowering *lowering, uint32_t reference,
                            const Signature &signature)
{
    for (uint32_t known : lowering->declared)
        if (known == reference)
            return;
    lowering->declared.push_back(reference);
    static thread_local common::Buffer text;
    if (!text.p)
        port::vtext_init(&text, static_cast<size_t>(1) << 24);
    text.n = 0;
    common::vtext_string_append(&text, "\t.functype\t");
    codegen_reference_name_append(lowering->unit, &text, reference);
    common::vtext_char_append(&text, ' ');
    signature_append(&text, signature);
    common::vtext_char_append(&text, '\n');
    outside_names_append(lowering->unit, &text, reference);
    for (size_t i = 0; i < text.n; i++)
        lowering->declarations.push_back(text.p[i]);
}

VPRIV void library_call(Lowering *lowering, const char *name,
                        const char *parameters, char result)
{
    bool known = false;

    for (const char *have : lowering->library_declared)
        known = known || !strcmp(have, name);
    if (!known) {
        Signature signature;
        static thread_local common::Buffer text;

        lowering->library_declared.push_back(name);
        for (const char *p = parameters; *p; p++)
            signature.parameters.push_back(*p);
        signature.result = result;
        if (!text.p)
            port::vtext_init(&text, static_cast<size_t>(1) << 16);
        text.n = 0;
        common::buffer_format_append(&text, "\t.functype\t%s ", name);
        signature_append(&text, signature);
        common::vtext_char_append(&text, '\n');
        for (size_t i = 0; i < text.n; i++)
            lowering->declarations.push_back(text.p[i]);
    }
    common::buffer_format_append(lowering->out, "\tcall\t%s\n", name);
}

/* the definition of function symbol `index`, itself when the unit has none.
   A call of an undeclared function declares it in its block, which is
   another symbol than the file's later definition of that name */
static SymbolInfo function_definition(const cc::Unit *c, uint32_t index)
{
    SymbolInfo symbol = SymbolInfo::of(c, index, true);

    if (symbol.has_body || !symbol.local || !symbol.name_id || c->usyms)
        return symbol;
    for (uint32_t i = 1; i < codegen_symbol_count(c); i++) {
        const cc::Sym &other = c->syms[i];

        if (other.name == symbol.name_id && !other.depth && other.body &&
            other.kind == cc::AstSymbolFunction)
            return SymbolInfo::of(c, i, false);
    }
    return symbol;
}

/* the type the unit declares function symbol `reference` with */
static bool symbol_signature(cc::Unit *c, uint32_t reference,
                             Signature *signature)
{
    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
        return false;
    SymbolInfo symbol =
        SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(reference), false);
    if (symbol.kind != cc::AstSymbolFunction ||
        KIND(c, symbol.type) != cc::AstTypeFunction)
        return false;
    /* a front end that builds VIR gives no C type: the function's own
       signature, or the one it noted for a function it only names */
    if (c->prebuilt_functions) {
        const uint32_t *words = c->prebuilt_functions->signature(
            codegen_symbol_canonical(c, CODEGEN_REFERENCE_INDEX(reference)));

        return words && signature_letters(words, is_32, signature);
    }
    wasm_abi_function_signature(c, symbol.type, &signature->parameters,
                                &signature->result);
    if (!(T(c, symbol.type)->flags & cc::AstTypeFlagNoPrototype))
        return true;
    /* without a prototype: a definition here has its parameters' types (a
       float one arrives as the double the caller promoted it to); a
       function only declared has the type its first call gives it */
    SymbolInfo definition =
        function_definition(c, CODEGEN_REFERENCE_INDEX(reference));
    if (!definition.body)
        return false;
    const bool variadic =
        (T(c, symbol.type)->flags & cc::AstTypeFlagVariadic) != 0;
    if (variadic)
        signature->parameters.pop_back();
    for (uint32_t i = 0; i < N(definition.body)->aux; i++) {
        cc::AstQualifiedType type =
            c->syms[c->lists[N(definition.body)->a + i]].ty;
        common::vector<char> one;
        char none = 0;

        if (KIND(c, type) == cc::AstTypeFloat)
            type = codegen_type_primitive(cc::AstTypeDouble);
        wasm_abi_parameter_letters(c, type, &one);
        (void)none;
        for (char letter : one)
            signature->parameters.push_back(letter);
    }
    if (variadic)
        signature->parameters.push_back(address_letter(is_32));
    return true;
}

static bool symbol_signature(Lowering *lowering, uint32_t reference,
                             Signature *signature)
{
    return unit_symbol_signature(lowering->unit, reference, signature);
}

} // namespace wasm

/* the .functype line of function `reference`, where data names it: an
   undefined function is an import, which has a type */
VPRIV void wasm_function_type_append(cc::Unit *c, common::Buffer *b,
                                     uint32_t reference)
{
    wasm::Signature signature;

    /* (one without a prototype, or, as clang, of a class not complete in this
       unit, in a virtual table: no parameters) */
    if (!wasm::unit_symbol_signature(c, reference, &signature)) {
        if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
            return;
        SymbolInfo symbol =
            SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(reference), false);
        if (symbol.kind != cc::AstSymbolFunction ||
            (!c->prebuilt_functions &&
             KIND(c, symbol.type) != cc::AstTypeFunction))
            return;
    }
    common::vtext_string_append(b, "\t.functype\t");
    codegen_reference_name_append(c, b, reference);
    common::vtext_char_append(b, ' ');
    wasm::signature_append(b, signature);
    common::vtext_char_append(b, '\n');
    wasm::outside_names_append(c, b, reference);
}

namespace wasm
{

/* a function's address in the body: declared with the unit's type for it */
VPRIV void function_reference_declare(Lowering *lowering, uint32_t reference)
{
    Signature signature;

    /* (one only declared without a prototype: the type's, no parameters) */
    if (!symbol_signature(lowering->unit, reference, &signature) &&
        !reference_is_function(lowering, reference))
        fail(lowering, "the address of a function without a type");
    function_declare(lowering, reference, signature);
}

/* what an unnamed argument's piece takes in the buffer */
static uint32_t letter_bytes(char letter)
{
    switch (letter) {
    case 'i':
    case 'f':
        return 4;
    case 'l':
    case 'd':
        return 8;
    default:
        return 16;
    }
}

struct CallWalk {
    const uint32_t *signature;
    uint32_t group_count;
    bool variadic;
    uint64_t cursor; /* in the outgoing area */
};

/* an unnamed register group in the buffer: its offset, and the cursor past it */
static uint64_t unnamed_place(const Lowering *lowering, const uint32_t *group,
                              uint64_t *cursor)
{
    uint64_t bytes = 0;
    uint32_t alignment = 1;

    for (uint32_t piece = 0; piece < VIR_GROUP_PIECE_COUNT(group[0]); piece++) {
        uint32_t size =
            letter_bytes(group_piece_letter(lowering, group, piece));
        bytes += size;
        alignment = std::max(alignment, size);
    }
    /* (16 bytes: an __int128, a binary128 or a vector, aligned as its
       type is) */
    if (bytes == 16)
        alignment = uint32_t{1} << VIR_GROUP_ALIGN_LOG2(group[1]);
    uint64_t at = common::align_up_power(*cursor, alignment);
    *cursor = at + bytes;
    return at;
}

VPRIV uint64_t call_outgoing_bytes(Lowering *lowering, const vir::Insn *call)
{
    const vir::Function *f = lowering->function;
    const uint32_t *words = &f->extra[call->b];
    const uint32_t count = VIR_SIGNATURE_GROUP_COUNT(words[0]);
    const bool variadic = VIR_SIGNATURE_IS_VARIADIC(words[0]);
    const uint64_t word = address_bytes(lowering);
    uint64_t cursor = 0;

    for (uint32_t g = 0; g < count; g++) {
        const uint32_t *group = words + 3 + 2 * g;

        if (VIR_GROUP_KIND(group[0]) == vir::VirGroupMem)
            cursor =
                common::align_up_power(
                    cursor, uint64_t{1} << VIR_GROUP_ALIGN_LOG2(group[1])) +
                VIR_GROUP_SIZE(group[1]);
    }
    if (!variadic)
        return cursor;
    cursor = common::align_up_power(cursor, 16);
    for (uint32_t g = 0; g < count; g++) {
        const uint32_t *group = words + 3 + 2 * g;

        if (!group_is_unnamed(group))
            continue;
        if (VIR_GROUP_KIND(group[0]) == vir::VirGroupMem)
            cursor = common::align_up_power(cursor, word) + word;
        else
            unnamed_place(lowering, group, &cursor);
    }
    return cursor;
}

/* the frame's address plus offset */
static void frame_address_push(Lowering *lowering, uint64_t offset)
{
    line_unsigned(lowering, "local.get", lowering->frame_local);
    if (offset) {
        address_constant(lowering, static_cast<int64_t>(offset));
        address_add(lowering);
    }
}

/* value, an i64 or an address, as a piece of letter `letter` */
static void piece_push(Lowering *lowering, uint32_t value, char letter)
{
    char have = type_letter(lowering, lowering->function->insns[value].type);

    if (letter == 'W') {
        if (!vir::type_is_vector(lowering->function->insns[value].type))
            fail(lowering, "a wide argument that is no vector");
        wide_word_push(lowering, value, 0);
        wide_word_push(lowering, value, 1);
        return;
    }

    if (have == 'l' && letter == 'i') {
        low_push(lowering, value);
        return;
    }
    value_push(lowering, value);
    if (have == letter)
        return;
    if (have == 'i' && letter == 'l')
        line(lowering, "i64.extend_i32_u");
    else
        fail(lowering, "an argument of another type than its piece");
}

static void store_line(Lowering *lowering, char letter, uint64_t offset)
{
    common::Buffer *out = lowering->out;

    common::vtext_char_append(out, '\t');
    common::vtext_string_append(out, letter_name(letter));
    common::vtext_string_append(out, ".store\t");
    common::vtext_unsigned_append(out, offset);
    common::vtext_char_append(out, '\n');
}

/* size bytes from the address `source` to the frame at offset */
/* memcpy of what is on the stack: to, from, size */
static void memory_copy(Lowering *lowering)
{
    if (lowering->features & ::wasm::FeatureBulkMemory) {
        line(lowering, "memory.copy\t0, 0");
        return;
    }
    Signature memcpy_type;
    const char address = address_letter(lowering);
    memcpy_type.parameters.push_back(address);
    memcpy_type.parameters.push_back(address);
    memcpy_type.parameters.push_back(address);
    memcpy_type.result = address;
    function_declare(lowering, CODEGEN_FIXED_REFERENCE(CodegenLibraryMemcpy),
                     memcpy_type);
    line(lowering, "call\tmemcpy");
    line(lowering, "drop");
}

static void copy_to_frame(Lowering *lowering, uint64_t offset, uint32_t source,
                          uint64_t size)
{
    if (copy_is_small(lowering, size)) {
        const CopyAddress from = copy_address(lowering, source);
        copy_small(lowering, {.local = lowering->frame_local, .offset = offset},
                   from, size);
        return;
    }
    frame_address_push(lowering, offset);
    address_push(lowering, source);
    address_constant(lowering, static_cast<int64_t>(size));
    memory_copy(lowering);
}
/* ---- setjmp and longjmp ----
 *
 * As clang with -fwasm-exceptions (LLVM's WebAssemblyLowerEmscriptenEHSjLj,
 * "Wasm setjmp / longjmp handling"), over the library's three functions:
 * setjmp(env) is __wasm_setjmp(env, N, identity), which notes that call N
 * of this activation, whose identity is the address of a word in its
 * frame, is where env returns to; longjmp(env, value) is
 * __wasm_longjmp(env, value), which throws the tag __c_longjmp with the
 * address of {env, value}.  The function's body is in a try: what it
 * catches is asked of __wasm_setjmp_test(env, identity), which answers N
 * when env was set by this activation and 0 when not, and then the
 * exception goes on to the callers.  N's setjmp returns a second time by
 * running its block again from the top with everything before the call
 * left out: a block's code up to each setjmp is in a block of
 * WebAssembly's, skipped when the call returned to is that one or a later
 * one.  A value is a local, and a local keeps what it held at the longjmp.
 */

/* 1: `call` is of setjmp; 2: of longjmp; 0: of another function */
VPRIV int call_jump_kind(Lowering *lowering, const vir::Insn *call)
{
    cc::Unit *c = lowering->unit;
    const vir::Insn *callee = &lowering->function->insns[call->a];

    if ((call->op != vir::Op::Call && call->op != vir::Op::Invoke) ||
        callee->op != vir::Op::Symaddr || callee->b || callee->c ||
        CODEGEN_REFERENCE_KIND(callee->a) != CodegenReferenceSymbol)
        return 0;
    uint32_t symbol =
        codegen_symbol_canonical(c, CODEGEN_REFERENCE_INDEX(callee->a));
    uint32_t name = SymbolInfo::of(c, symbol, false).name_id;

    if (CODEGEN_IDENTIFIER_IS(name, "setjmp") ||
        CODEGEN_IDENTIFIER_IS(name, "_setjmp"))
        return 1;
    if (CODEGEN_IDENTIFIER_IS(name, "longjmp") ||
        CODEGEN_IDENTIFIER_IS(name, "_longjmp"))
        return 2;
    return 0;
}

static void jump_feature_check(Lowering *lowering)
{
    if (!(lowering->features & ::wasm::FeatureExceptionHandling))
        fail(lowering, "setjmp and longjmp without -fwasm-exceptions "
                       "(emscripten's JavaScript scheme)");
}

/* the block a setjmp's second return skips: up to the next setjmp of the
   block being lowered */
VPRIV void setjmp_region_open(Lowering *lowering)
{
    line(lowering, "block");
    line_unsigned(lowering, "local.get", lowering->resume_local);
    line_unsigned(lowering, "i32.const", lowering->setjmp_blocks.size() + 1);
    line(lowering, "i32.ge_u\n\tbr_if\t0");
    lowering->nesting++;
}

static void frame_place_push(Lowering *lowering, uint64_t offset)
{
    line_unsigned(lowering, "local.get", lowering->frame_local);
    if (offset) {
        address_constant(lowering, static_cast<int64_t>(offset));
        address_add(lowering);
    }
}

static void setjmp_lower(Lowering *lowering, uint32_t value)
{
    vir::Function *f = lowering->function;
    const vir::Insn *call = &f->insns[value];
    const char address = address_letter(lowering);
    const std::array<char, 4> parameters = {address, 'i', address, 0};
    const char want = type_letter(lowering, call->type);

    jump_feature_check(lowering);
    lowering->setjmp_blocks.push_back(lowering->block);
    const uint32_t number = lowering->setjmp_blocks.size();
    address_push(lowering, f->extra[call->c + 1]);
    line_unsigned(lowering, "i32.const", number);
    frame_place_push(lowering, lowering->setjmp_identity);
    library_call(lowering, "__wasm_setjmp", parameters.data(), 0);
    if (want) {
        integer_constant(lowering, want, 0);
        value_pop(lowering, value);
    }
    lowering->nesting--;
    line(lowering, "end_block");
    /* the second return: the value longjmp was given */
    line_unsigned(lowering, "local.get", lowering->resume_local);
    line_unsigned(lowering, "i32.const", number);
    line(lowering, "i32.eq\n\tif");
    if (want) {
        line_unsigned(lowering, "local.get", lowering->setjmp_value_local);
        if (want == 'l')
            line(lowering, "i64.extend_i32_s");
        value_pop(lowering, value);
    }
    line(lowering, "i32.const\t0");
    line_unsigned(lowering, "local.set", lowering->resume_local);
    line(lowering, "end_if");
    /* (the block's next setjmp, if it has one) */
    const vir::Block *block = &f->blocks[lowering->block];
    for (uint32_t v = value + 1; v < block->first + block->insn_count; v++)
        if (call_jump_kind(lowering, &f->insns[v]) == 1) {
            setjmp_region_open(lowering);
            break;
        }
}

static void longjmp_lower(Lowering *lowering, uint32_t value)
{
    vir::Function *f = lowering->function;
    const vir::Insn *call = &f->insns[value];
    const std::array<char, 3> parameters = {address_letter(lowering), 'i', 0};
    const uint32_t second = f->extra[call->c + 2];

    jump_feature_check(lowering);
    address_push(lowering, f->extra[call->c + 1]);
    value_push(lowering, second);
    if (type_letter(lowering, f->insns[second].type) == 'l')
        line(lowering, "i32.wrap_i64");
    library_call(lowering, "__wasm_longjmp", parameters.data(), 0);
    line(lowering, "unreachable");
}

/* a line in front of the function, once: the directive, the name and the
   rest of the line */
VPRIV void declaration_add(Lowering *lowering, const char *directive,
                           const char *name, std::string_view rest)
{
    for (const char *have : lowering->library_declared)
        if (!strcmp(have, name))
            return;
    lowering->library_declared.push_back(name);
    for (std::string_view part :
         {std::string_view(directive), std::string_view(name), rest,
          std::string_view("\n")})
        for (char c : part)
            lowering->declarations.push_back(c);
}

/* an exception's tag, whose value is an address */
VPRIV void tag_declare(Lowering *lowering, const char *tag)
{
    const char *type = " i64";
    if (lowering->is_32)
        type = " i32";
    declaration_add(lowering, "\t.tagtype\t", tag, type);
}

/* what follows the body's try: a longjmp to one of this activation's
   setjmps runs the function again from that call, another's goes on */
VPRIV void setjmp_catch_lower(Lowering *lowering)
{
    const char *type = address_type(lowering);
    const char letter = address_letter(lowering);
    const std::array<char, 3> test = {letter, letter, 0},
                              again = {letter, 'i', 0};
    const uint32_t thrown = local_new(lowering, letter);
    common::Buffer *out = lowering->out;
    static constexpr const char *tag = "__c_longjmp";

    tag_declare(lowering, tag);
    common::buffer_format_append(out, "\tcatch\t%s\n", tag);
    line_unsigned(lowering, "local.set", thrown);
    stack_pointer_reset(lowering);
    /* {env, value} */
    line_unsigned(lowering, "local.get", thrown);
    common::buffer_format_append(out, "\ti32.load\t%u\n",
                                 address_bytes(lowering));
    line_unsigned(lowering, "local.set", lowering->setjmp_value_local);
    line_unsigned(lowering, "local.get", thrown);
    common::buffer_format_append(out, "\t%s.load\t0\n", type);
    line_unsigned(lowering, "local.tee", thrown);
    frame_place_push(lowering, lowering->setjmp_identity);
    library_call(lowering, "__wasm_setjmp_test", test.data(), 'i');
    line_unsigned(lowering, "local.tee", lowering->resume_local);
    line(lowering, "i32.eqz\n\tif");
    line_unsigned(lowering, "local.get", thrown);
    line_unsigned(lowering, "local.get", lowering->setjmp_value_local);
    library_call(lowering, "__wasm_longjmp", again.data(), 0);
    line(lowering, "unreachable\n\tend_if");
    for (uint32_t k = 0; k < lowering->setjmp_blocks.size(); k++) {
        line_unsigned(lowering, "local.get", lowering->resume_local);
        line_unsigned(lowering, "i32.const", k + 1);
        line(lowering, "i32.eq\n\tif");
        line_unsigned(lowering, "i32.const", lowering->setjmp_blocks[k]);
        line_unsigned(lowering, "local.set", lowering->block_local);
        line(lowering, "end_if");
    }
    /* (the loop around the try) */
    line(lowering, "br\t1");
}

/* whether the call is a jump (return_call): one that must be, or that
   the return after it only passes on, and whose result the function's is */
static bool call_is_tail(Lowering *lowering, uint32_t value,
                         const Signature &signature)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *call = &f->insns[value];
    const uint32_t *words = &f->extra[call->b];

    if (!(lowering->features & ::wasm::FeatureTailCall) ||
        call->op != vir::Op::Call ||
        signature.result != lowering->signature.result ||
        VIR_SIGNATURE_IS_VARIADIC(words[0]) ||
        result_is_by_address(words) != lowering->result_by_address)
        return false;
    if (call->flags & vir::VirInsnFlagCallMusttail)
        return true;
    return lowering->may_tail_call && !lowering->result_by_address &&
           !call_outgoing_bytes(lowering, call) &&
           virbuild_call_is_sibling(lowering->context, f,
                                    signature.result == 'i', true,
                                    lowering->block, value);
}

/* a tail call's arguments passed by address: this frame, where their copies
   are, ends before the call, so they go on to where this function's own
   were passed, which the caller's frame has room for (the types are the
   same: [ext:clang_musttail]) */
static void tail_copies_move(Lowering *lowering, const uint32_t *words)
{
    const vir::Function *f = lowering->function;
    const uint32_t *own = &f->extra[f->signature];
    const uint32_t count = VIR_SIGNATURE_GROUP_COUNT(words[0]);
    uint64_t cursor = 0;

    for (uint32_t g = 0; g < count; g++) {
        const uint32_t *group = words + 3 + 2 * g;

        if (VIR_GROUP_KIND(group[0]) != vir::VirGroupMem)
            continue;
        if (g >= VIR_SIGNATURE_GROUP_COUNT(own[0]) ||
            VIR_GROUP_KIND(own[3 + 2 * g]) != vir::VirGroupMem ||
            VIR_GROUP_SIZE(own[4 + 2 * g]) != VIR_GROUP_SIZE(group[1]))
            fail(lowering, "a tail call with other arguments in memory");
        cursor = common::align_up_power(
            cursor, uint64_t{1} << VIR_GROUP_ALIGN_LOG2(group[1]));
        line_unsigned(lowering, "local.get", lowering->group_parameters[g]);
        frame_address_push(lowering, cursor);
        address_constant(lowering,
                         static_cast<int64_t>(VIR_GROUP_SIZE(group[1])));
        memory_copy(lowering);
        cursor += VIR_GROUP_SIZE(group[1]);
    }
}

/* whether the function is the C library's `name`, which has C's linkage */
static bool symbol_is_named(const Lowering *lowering, uint32_t reference,
                            std::string_view name)
{
    if (CODEGEN_REFERENCE_KIND(reference) == CodegenReferenceName) {
        if (const char *runtime = gen::runtime_name(reference))
            return name == runtime;
        return name == cc::builtin_name_get(CODEGEN_REFERENCE_INDEX(reference));
    }
    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
        return false;
    const SymbolInfo symbol =
        SymbolInfo::of(lowering->unit, CODEGEN_REFERENCE_INDEX(reference));
    return symbol.name && symbol.storage != cc::AstStorageStatic &&
           name == std::string_view(symbol.name, symbol.name_length);
}

/* the instruction a function of the C library's is, as clang's (there is one
   rounding mode and no errno here), also where the unit defines it: C libraries
   write sqrt as `return __builtin_sqrt(x);`.  null: none, or a name that
   -fno-builtin leaves to the program */
static const char *math_instruction(const Lowering *lowering,
                                    uint32_t reference,
                                    const Signature &signature)
{
    struct Row {
        std::string_view name;
        const char *instruction;
        uint32_t operands;
    };
    static constexpr std::array<Row, 11> rows = {{
        {.name = "ceil", .instruction = "ceil", .operands = 1},
        {.name = "floor", .instruction = "floor", .operands = 1},
        {.name = "trunc", .instruction = "trunc", .operands = 1},
        {.name = "rint", .instruction = "nearest", .operands = 1},
        {.name = "nearbyint", .instruction = "nearest", .operands = 1},
        {.name = "roundeven", .instruction = "nearest", .operands = 1},
        {.name = "sqrt", .instruction = "sqrt", .operands = 1},
        {.name = "fabs", .instruction = "abs", .operands = 1},
        {.name = "copysign", .instruction = "copysign", .operands = 2},
        {.name = "fmaximum", .instruction = "max", .operands = 2},
        {.name = "fminimum", .instruction = "min", .operands = 2},
    }};
    const char letter = signature.result;

    if (letter != 'f' && letter != 'd')
        return nullptr;
    for (char parameter : signature.parameters)
        if (parameter != letter)
            return nullptr;
    constexpr std::string_view prefix = "__builtin_";
    const uint32_t index = CODEGEN_REFERENCE_INDEX(reference);
    std::string_view name;
    if (CODEGEN_REFERENCE_KIND(reference) == CodegenReferenceName) {
        /* (one the code generator names, or a builtin) */
        if (const char *runtime = gen::runtime_name(reference))
            name = runtime;
        else
            name = cc::builtin_name_get(index);
        if (name.starts_with(prefix))
            name.remove_prefix(prefix.size());
    } else if (CODEGEN_REFERENCE_KIND(reference) == CodegenReferenceSymbol) {
        const SymbolInfo symbol = SymbolInfo::of(lowering->unit, index);
        if (!symbol.name)
            return nullptr;
        name = std::string_view(symbol.name, symbol.name_length);
        if (name.starts_with(prefix))
            name.remove_prefix(prefix.size());
        else if (!cc::builtin_is_enabled(lowering->context->unit->options,
                                         symbol.name, symbol.name_length) ||
                 symbol.storage == cc::AstStorageStatic ||
                 (symbol.attributes && symbol.attributes->asmname))
            return nullptr;
    }
    if (letter == 'f') {
        if (!name.ends_with('f'))
            return nullptr;
        name.remove_suffix(1);
    }
    for (const Row &row : rows)
        if (row.name == name && row.operands == signature.parameters.size())
            return row.instruction;
    return nullptr;
}

VPRIV void call_lower(Lowering *lowering, uint32_t value)
{
    vir::Function *f = lowering->function;
    const vir::Insn *call = &f->insns[value];
    const uint32_t *words = &f->extra[call->b];
    const uint32_t count = VIR_SIGNATURE_GROUP_COUNT(words[0]);
    const bool variadic = VIR_SIGNATURE_IS_VARIADIC(words[0]);
    const uint64_t pointer = address_bytes(lowering);
    const uint32_t *operands = &f->extra[call->c + 1];
    const vir::Insn *callee = &f->insns[call->a];
    Signature signature, declared;
    uint64_t cursor = 0, buffer = 0;
    uint32_t next = 0;

    switch (call_jump_kind(lowering, call)) {
    case 1:
        setjmp_lower(lowering, value);
        return;
    case 2:
        longjmp_lower(lowering, value);
        return;
    default:
        break;
    }
    signature_of_vir(lowering, words, &signature);
    /* (a copy whose result nothing reads is called as if it had none) */
    if (!signature.result && callee->op == vir::Op::Symaddr &&
        (callee->a == CODEGEN_FIXED_REFERENCE(CodegenLibraryMemcpy) ||
         callee->a == CODEGEN_FIXED_REFERENCE(CodegenLibraryMemmove) ||
         callee->a == CODEGEN_FIXED_REFERENCE(CodegenLibraryMemset)))
        signature.result = address_letter(lowering);
    /* a direct call: of a function whose type here is the call's (a call of
       another type, as of a function declared without a prototype, goes
       through the table: it works where the definition has the call's type) */
    bool direct = callee->op == vir::Op::Symaddr && !callee->b && !callee->c &&
                  reference_is_function(lowering, callee->a);
    /* ... and a call of another type than a function defined here has is
       made with the definition's: what it has no argument for is zero, what
       the definition has no parameter for is dropped, as LLVM's wrappers
       for a call through a cast (WebAssemblyFixFunctionBitcasts) */
    bool adapted = false;
    if (direct && symbol_signature(lowering, callee->a, &declared) &&
        !signatures_equal(signature, declared)) {
        adapted = function_definition(lowering->unit,
                                      CODEGEN_REFERENCE_INDEX(callee->a))
                      .has_body &&
                  VIR_GROUP_KIND(words[1]) != vir::VirGroupSret &&
                  !result_is_by_address(words) && !variadic;
        direct = adapted;
    }
    /* (__builtin_memcpy_inline has no result, and memcpy, called for it, has) */
    if (direct && !adapted && !signature.result &&
        symbol_is_named(lowering, callee->a, "memcpy"))
        signature.result = address_letter(lowering);
    const char *instruction = nullptr;
    if (direct && !adapted)
        instruction = math_instruction(lowering, callee->a, signature);
    const bool tail = !adapted && !is_memset && !instruction &&
                      call_is_tail(lowering, value, signature);
    uint32_t pushed = 0;
    if (VIR_GROUP_KIND(words[1]) == vir::VirGroupSret) {
        address_push(lowering, operands[next++]);
    } else if (tail && result_is_by_address(words)) {
        line_unsigned(lowering, "local.get", 0);
    } else if (result_is_by_address(words)) {
        if (call->type != vir::Type::Multi && !vir::type_is_vector(call->type))
            fail(lowering, "a result in memory of a call of another type");
        wide_address_push(lowering, value);
        address_narrow(lowering);
    }
    for (uint32_t g = 0; g < count; g++) {
        const uint32_t *group = words + 3 + 2 * g;

        if (variadic && group_is_unnamed(group))
            break;
        if (VIR_GROUP_KIND(group[0]) == vir::VirGroupMem) {
            cursor = common::align_up_power(
                cursor, uint64_t{1} << VIR_GROUP_ALIGN_LOG2(group[1]));
            copy_to_frame(lowering, cursor, operands[next++],
                          VIR_GROUP_SIZE(group[1]));
            if (tail)
                line_unsigned(lowering, "local.get",
                              lowering->group_parameters[g]);
            else
                frame_address_push(lowering, cursor);
            cursor += VIR_GROUP_SIZE(group[1]);
            continue;
        }
        for (uint32_t piece = 0; piece < VIR_GROUP_PIECE_COUNT(group[0]);
             piece++) {
            piece_push(lowering, operands[next++],
                       group_piece_letter(lowering, group, piece));
            if (is_memset && pushed == 1)
                line(lowering, "i32.wrap_i64");
            pushed++;
        }
    }
    if (variadic) {
        /* the copies of the unnamed arguments passed by address first */
        uint32_t operand = next;
        common::vector<uint64_t> copies;
        for (uint32_t g = 0; g < count; g++) {
            const uint32_t *group = words + 3 + 2 * g;

            if (!group_is_unnamed(group))
                continue;
            if (VIR_GROUP_KIND(group[0]) == vir::VirGroupMem) {
                cursor = common::align_up_power(
                    cursor, uint64_t{1} << VIR_GROUP_ALIGN_LOG2(group[1]));
                copy_to_frame(lowering, cursor, operands[operand++],
                              VIR_GROUP_SIZE(group[1]));
                copies.push_back(cursor);
                cursor += VIR_GROUP_SIZE(group[1]);
            } else {
                operand += VIR_GROUP_PIECE_COUNT(group[0]);
            }
        }
        buffer = common::align_up_power(cursor, 16);
        cursor = buffer;
        uint32_t copy = 0;
        bool any = false;
        for (uint32_t g = 0; g < count; g++) {
            const uint32_t *group = words + 3 + 2 * g;

            if (!group_is_unnamed(group))
                continue;
            any = true;
            if (VIR_GROUP_KIND(group[0]) == vir::VirGroupMem) {
                cursor = common::align_up_power(cursor, pointer);
                line_unsigned(lowering, "local.get", lowering->frame_local);
                frame_address_push(lowering, copies[copy++]);
                store_line(lowering, address_letter(lowering), cursor);
                cursor += pointer;
                next++;
                continue;
            }
            uint64_t at = unnamed_place(lowering, group, &cursor);
            for (uint32_t piece = 0; piece < VIR_GROUP_PIECE_COUNT(group[0]);
                 piece++) {
                char letter = group_piece_letter(lowering, group, piece);

                if (letter == 'W') {
                    for (uint32_t word = 0; word < 2; word++) {
                        line_unsigned(lowering, "local.get",
                                      lowering->frame_local);
                        wide_word_push(lowering, operands[next], word);
                        store_line(lowering, 'l', at + 8 * word);
                    }
                    next++;
                    at += 16;
                    continue;
                }
                line_unsigned(lowering, "local.get", lowering->frame_local);
                piece_push(lowering, operands[next++], letter);
                store_line(lowering, letter, at);
                at += letter_bytes(letter);
            }
        }
        if (any)
            frame_address_push(lowering, buffer);
        else
            address_constant(lowering, 0);
    }
    common::Buffer *out = lowering->out;
    const char *jump = "";
    if (tail) {
        tail_copies_move(lowering, words);
        epilogue(lowering);
        jump = "return_";
    }
    if (adapted) {
        /* the arguments, pushed as the call has them, to locals; then as
           the definition takes them */
        common::vector<uint32_t> held;

        for (uint32_t i = signature.parameters.size(); i-- > 0;) {
            held.push_back(local_new(lowering, signature.parameters[i]));
            line_unsigned(lowering, "local.set", held.back());
        }
        for (uint32_t i = 0; i < declared.parameters.size(); i++) {
            const char want = declared.parameters[i];
            char have = 0;
            if (i < signature.parameters.size())
                have = signature.parameters[i];

            if (have)
                line_unsigned(lowering, "local.get",
                              held[signature.parameters.size() - 1 - i]);
            if (have == want)
                continue;
            if (have == 'l' && want == 'i') {
                line(lowering, "i32.wrap_i64");
            } else if (have == 'i' && want == 'l') {
                line(lowering, "i64.extend_i32_s");
            } else if (have == 'f' && want == 'd') {
                line(lowering, "f64.promote_f32");
            } else if (have == 'd' && want == 'f') {
                line(lowering, "f32.demote_f64");
            } else {
                if (have)
                    line(lowering, "drop");
                common::buffer_format_append(out, "\t%s.const\t0\n",
                                             letter_name(want));
            }
        }
        function_declare(lowering, callee->a, declared);
        common::vtext_string_append(out, "\tcall\t");
        codegen_reference_name_append(lowering->unit, out, callee->a);
        common::vtext_char_append(out, '\n');
        if (declared.result && !signature.result) {
            line(lowering, "drop");
        } else if (!declared.result && signature.result) {
            common::buffer_format_append(out, "\t%s.const\t0\n",
                                         letter_name(signature.result));
        } else if (declared.result != signature.result) {
            line(lowering, "drop");
            common::buffer_format_append(out, "\t%s.const\t0\n",
                                         letter_name(signature.result));
        }
    } else if (instruction) {
        common::buffer_format_append(
            out, "\t%s.%s\n", letter_name(signature.result), instruction);
    } else if (direct) {
        function_declare(lowering, callee->a, signature);
        common::buffer_format_append(out, "\t%scall\t", jump);
        codegen_reference_name_append(lowering->unit, out, callee->a);
        common::vtext_char_append(out, '\n');
    } else {
        address_push(lowering, call->a);
        common::buffer_format_append(
            out, "\t%scall_indirect\t__indirect_function_table, ", jump);
        signature_append(out, signature);
        common::vtext_char_append(out, '\n');
    }
    if (tail)
        return;
    if (signature.result) {
        char want = type_letter(lowering, call->type);

        if (!want) {
            line(lowering, "drop");
        } else {
            if (want == 'l' && signature.result == 'i')
                line(lowering, "i64.extend_i32_u");
            else if (want == 'i' && signature.result == 'l')
                line(lowering, "i32.wrap_i64");
            else if (want != signature.result)
                fail(lowering, "a result of another type than its piece");
            value_pop(lowering, value);
        }
    } else if (type_letter(lowering, call->type) == 'v') {
        /* (binary128's two words, from memory) */
        wide_address_push(lowering, value);
        address_narrow(lowering);
        line(lowering, "v128.load\t0:p2align=0");
        value_pop(lowering, value);
    }
    if (call->flags & vir::VirInsnFlagCallNoreturn)
        line(lowering, "unreachable");
}

/* va_arg: the address of the next unnamed argument of the group at extra[b],
   and the list past it */
VPRIV void variadic_argument_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    const uint32_t *group = &f->extra[in->b];
    const char *type = address_type(lowering);
    const uint64_t word = address_bytes(lowering);
    const bool by_address = VIR_GROUP_KIND(group[0]) == vir::VirGroupMem;
    uint64_t bytes = word, zero = 0;
    auto alignment = static_cast<uint32_t>(word);
    common::Buffer *out = lowering->out;

    if (!by_address) {
        uint64_t end = 0;
        uint64_t at = unnamed_place(lowering, group, &end);
        (void)at;
        bytes = end;
        alignment = 1;
        for (uint32_t piece = 0; piece < VIR_GROUP_PIECE_COUNT(group[0]);
             piece++)
            alignment = std::max(alignment, letter_bytes(group_piece_letter(
                                                lowering, group, piece)));
        if (VIR_GROUP_PIECE_COUNT(group[0]) == 2)
            alignment = 16;
        (void)zero;
    }
    /* the list's pointer, rounded up to the argument's alignment */
    address_push(lowering, in->a);
    common::buffer_format_append(out, "\t%s.load\t0\n", type);
    if (alignment > 4) {
        address_constant(lowering, alignment - 1);
        common::buffer_format_append(out, "\t%s.add\n", type);
        address_constant(lowering, -static_cast<int64_t>(alignment));
        common::buffer_format_append(out, "\t%s.and\n", type);
    }
    address_widen(lowering);
    value_pop(lowering, value);
    address_push(lowering, in->a);
    address_push(lowering, value);
    address_constant(lowering, static_cast<int64_t>(bytes));
    common::buffer_format_append(out, "\t%s.add\n\t%s.store\t0\n", type, type);
    if (by_address) {
        address_push(lowering, value);
        common::buffer_format_append(out, "\t%s.load\t0\n", type);
        address_widen(lowering);
        value_pop(lowering, value);
    }
}

} // namespace wasm

/* a function's address in a variable's initializer: the symbol is a
   function, with the unit's type for it, to the linker too */
VPRIV void wasm_function_type_append(cc::Unit *c, common::Buffer *b,
                                     uint32_t reference)
{
    wasm::Signature signature;

    if (CODEGEN_REFERENCE_KIND(reference) != CodegenReferenceSymbol)
        return;
    SymbolInfo symbol =
        SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(reference), false);
    if (symbol.kind != cc::AstSymbolFunction ||
        KIND(c, symbol.type) != cc::AstTypeFunction)
        return;
    wasm::symbol_signature(c, reference, &signature);
    common::vtext_string_append(b, "\t.functype\t");
    codegen_reference_name_append(c, b, reference);
    common::vtext_char_append(b, ' ');
    wasm::signature_append(b, signature);
    common::vtext_char_append(b, '\n');
}
} // namespace codegen
