/*
 * static-storage.cpp: [basic.start] variables of static storage duration:
 * their objects' bytes where the initializer is constant
 * ([basic.start.static]), else a function that initializes them before
 * main ([basic.start.dynamic]) or where control first passes through their
 * declaration ([stmt.dcl]/3), and their destruction at exit
 * ([basic.start.term]).  Ported from emit/static-storage.cpp,
 * emit/constant-data.cpp and vir-build/declarations.cpp.
 */
#include "lowering.h"
#include "mangling.h"
#include "../model/class.h"
#include "../context/restore.h"
#include <algorithm>
#include <bit>

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::FunctionBuilder;
using codegen::gen::Label;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* an object larger than this is not written out: it is initialized by
   code, unless it is zero */
static constexpr uint64_t image_limit = uint64_t{1} << 26;

template <class T> static CheckedSpan<const T> span_of(const OwnedArray<T> &a)
{
    return CheckedSpan<const T>(a.data(), a.size());
}

static Optional<Lowering::ConstantAddress>
displaced(Optional<Lowering::ConstantAddress> address, int64_t bytes)
{
    if (!address)
        return none_value;
    return Lowering::ConstantAddress{.symbol = address->symbol,
                                     .addend = address->addend + bytes};
}

/* the constant address of the object or function a glvalue designates */
Optional<Lowering::ConstantAddress>
Lowering::constant_address(Expression glvalue)
{
    switch (glvalue.kind()) {
    case ExpressionKind::StringLiteral:
        return ConstantAddress{.symbol = string_symbol(glvalue)};
    case ExpressionKind::Name: {
        if (auto function = glvalue.named().as_function())
            return ConstantAddress{.symbol = function_symbol(*function)};
        auto variable = glvalue.named().as_variable();
        if (!variable ||
            variable->storage_duration() != StorageDuration::Static)
            return none_value;
        if (variable->type().as_reference()) {
            /* [expr.const]/11: what a reference initialized by a constant
               refers to */
            if (!variable->initializer() || !variable->is_defined())
                return none_value;
            if (variable->initializer()->kind() == ExpressionKind::Materialize)
                return none_value;
            return constant_address(*variable->initializer());
        }
        auto symbol = variable_symbol(*variable);
        if (!symbol)
            return none_value;
        return ConstantAddress{.symbol = *symbol};
    }
    case ExpressionKind::Indirection:
        return constant_pointer(glvalue.operand());
    case ExpressionKind::Member: {
        if (glvalue.accessed_member().type().as_reference())
            return none_value;
        return displaced(
            constant_address(glvalue.object()),
            static_cast<int64_t>(glvalue.accessed_member().offset()));
    }
    case ExpressionKind::Conversion: {
        if (glvalue.conversion() != ConversionKind::DerivedToBase)
            return none_value;
        return displaced(
            constant_address(glvalue.operand()),
            static_cast<int64_t>(glvalue.operand()
                                     .type()
                                     .as_class()
                                     ->find_base(*glvalue.type().as_class())
                                     .first_offset));
    }
    /* [class.temporary]/6: a temporary bound to a reference of static
       storage duration, an object of its own */
    case ExpressionKind::Materialize:
        return constant_temporary(glvalue);
    default:
        return none_value;
    }
}

/* the constant address a pointer prvalue holds */
Optional<Lowering::ConstantAddress>
Lowering::constant_pointer(Expression pointer)
{
    switch (pointer.kind()) {
    case ExpressionKind::AddressOf:
        return constant_address(pointer.operand());
    case ExpressionKind::Conversion:
        switch (pointer.conversion()) {
        case ConversionKind::ArrayToPointer:
        case ConversionKind::FunctionToPointer:
            return constant_address(pointer.operand());
        case ConversionKind::Qualification:
        case ConversionKind::Identity:
        case ConversionKind::FunctionPointer:
        case ConversionKind::PointerToVoid:
            return constant_pointer(pointer.operand());
        case ConversionKind::DerivedToBase: {
            return displaced(
                constant_pointer(pointer.operand()),
                static_cast<int64_t>(
                    pointer.operand()
                        .type()
                        .as_pointer()
                        ->pointee()
                        .as_class()
                        ->find_base(
                            *pointer.type().as_pointer()->pointee().as_class())
                        .first_offset));
        }
        default:
            return none_value;
        }
    /* [expr.add]/4: an element of the same array */
    case ExpressionKind::Binary: {
        BinaryOperator op = pointer.binary_operator();
        if (op != BinaryOperator::Add && op != BinaryOperator::Subtract)
            return none_value;
        Expression base = pointer.left();
        Expression index = pointer.right();
        if (!base.type().as_pointer()) {
            base = pointer.right();
            index = pointer.left();
        }
        if (!base.type().as_pointer())
            return none_value;
        auto layout = context.layout(base.type().as_pointer()->pointee());
        auto count = static_value(index);
        auto address = constant_pointer(base);
        if (!layout || !count || !address)
            return none_value;
        int64_t bytes = *count * static_cast<int64_t>(layout->size);
        if (op == BinaryOperator::Subtract)
            bytes = -bytes;
        return displaced(address, bytes);
    }
    /* [expr.const]/4: a constexpr pointer's value */
    case ExpressionKind::LvalueToRvalue: {
        if (pointer.operand().kind() != ExpressionKind::Name)
            return none_value;
        auto variable = pointer.operand().named().as_variable();
        if (!variable || !variable->is_constexpr() || !variable->initializer())
            return none_value;
        return constant_pointer(*variable->initializer());
    }
    default:
        return none_value;
    }
}

void Lowering::write_scalar(Scalar scalar, int64_t value, uint64_t offset,
                            StaticImage &image)
{
    auto bits = static_cast<uint64_t>(value);
    /* a float's bytes are its own 32 bits (the model keeps the double of
       the same value) */
    if (scalar == Scalar::F32)
        bits = std::bit_cast<uint32_t>(
            static_cast<float>(std::bit_cast<double>(value)));
    /* (the targets are little-endian) */
    for (uint32_t i = 0; i < scalar_bytes(scalar); i++)
        image.bytes[offset + i] = static_cast<uint8_t>(bits >> (8 * i));
}

bool Lowering::image_bit_field(DataMember member, Expression initializer,
                               uint64_t offset, StaticImage &image)
{
    auto value = static_value(initializer);
    if (!value)
        return false;
    uint32_t width = member.bit_width();
    uint32_t shift = member.bit_shift();
    for (uint32_t i = 0; i < width && i < 64; i++) {
        uint32_t bit = shift + i;
        if ((static_cast<uint64_t>(*value) >> i) & 1)
            image.bytes[offset + bit / 8] |=
                static_cast<uint8_t>(1U << (bit % 8));
    }
    return true;
}

/* [basic.start.static]/2: the bytes of the object of type `type` at
   `offset` of `image` from a constant `initializer`; false when it is
   none the lowering can write */
bool Lowering::write_image(Type type, Expression initializer, uint64_t offset,
                           StaticImage &image)
{
    if (auto scalar = scalar_of(type)) {
        Optional<ConstantAddress> address;
        if (type.as_reference())
            address = constant_address(initializer);
        else if (auto known = static_value(initializer)) {
            write_scalar(*scalar, *known, offset, image);
            return true;
        } else if (type.as_pointer())
            address = constant_pointer(initializer);
        if (!address)
            return false;
        image.relocations.append({.offset = static_cast<uint32_t>(offset),
                                  .reference = address->symbol.reference(),
                                  .addend = address->addend,
                                  .size = 8,
                                  .image_relative = false});
        return true;
    }
    if (initializer.kind() == ExpressionKind::ValueInitialize)
        return trivially_default_constructible(type) &&
               !(type.as_class() && type.as_class()->is_polymorphic());
    if (auto array = type.as_array()) {
        auto element = context.layout(array->element());
        if (!element)
            return false;
        if (initializer.kind() == ExpressionKind::LvalueToRvalue) {
            Expression literal = initializer.operand();
            if (literal.kind() != ExpressionKind::StringLiteral)
                return false;
            StringUnits units = literal.string_units();
            for (uint32_t i = 0; i < units.count && i < array->bound(); i++)
                write_scalar(*scalar_of(array->element()),
                             context.code_unit(units, i),
                             offset + i * element->size, image);
            return true;
        }
        if (initializer.kind() != ExpressionKind::Aggregate)
            return false;
        uint32_t given = initializer.argument_count();
        for (uint32_t i = 0; i < given; i++) {
            uint64_t end = i + 1;
            if (i + 1 == given)
                end = array->bound();
            Expression value = initializer.argument(i);
            if (is_zero_initializer(value))
                continue;
            for (uint64_t k = i; k < end; k++)
                if (!write_image(array->element(), value,
                                 offset + k * element->size, image))
                    return false;
        }
        return true;
    }
    auto c = type.as_class();
    if (!c || c->is_polymorphic())
        return false;
    if (initializer.kind() == ExpressionKind::Aggregate)
        return aggregate_image(*c, initializer, offset, image);
    /* a constexpr constructor's, or a copy of a constant */
    OwnedArray<uint64_t> values;
    if (!initialization.object_values(type, initializer, values))
        return false;
    uint32_t next = 0;
    return write_values(type, values, next, offset, image);
}

bool Lowering::aggregate_image(Class c, Expression initializer, uint64_t offset,
                               StaticImage &image)
{
    uint32_t count = initializer.argument_count();
    uint32_t i = 0;
    for (BaseClass base : c.bases()) {
        if (i == count)
            return true;
        if (!write_image(Type::of_class(base.base), initializer.argument(i++),
                         offset + base.offset, image))
            return false;
    }
    bool union_ = c.key() == ClassKey::Union;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member || (member->bit_width() && member->name() == Name(0)))
            continue;
        if (i == count)
            return true;
        if (union_ && !(d == *initializer.declaration()))
            continue;
        Expression element = initializer.argument(i++);
        bool written = false;
        if (member->bit_width())
            written = image_bit_field(*member, element,
                                      offset + member->offset(), image);
        else
            written = write_image(member->type(), element,
                                  offset + member->offset(), image);
        if (!written)
            return false;
    }
    return true;
}

/* the scalars of an evaluated object, in the evaluator's order: the bases',
   then the members' */
bool Lowering::write_values(Type type, const OwnedArray<uint64_t> &values,
                            uint32_t &next, uint64_t offset, StaticImage &image)
{
    if (auto scalar = scalar_of(type)) {
        uint64_t value = values[next++];
        /* (a designator of the evaluation is no address) */
        if (type.as_reference() || (type.as_pointer() && value))
            return false;
        write_scalar(*scalar, static_cast<int64_t>(value), offset, image);
        return true;
    }
    auto c = type.as_class();
    if (!c)
        return false;
    if (c->key() == ClassKey::Union)
        return false;
    uint32_t first = next;
    for (BaseClass base : c->bases())
        if (!write_values(Type::of_class(base.base), values, next,
                          offset + base.offset, image))
            return false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            if (!write_values(member->type(), values, next,
                              offset + member->offset(), image))
                return false;
    /* (an empty class has one slot all the same) */
    if (next == first)
        next++;
    return true;
}

/* [dcl.stc]/9: a member "that ... can be modified even when it is a
   subobject of a const object" */
static bool has_mutable_member(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
    auto c = type.as_class();
    if (!c)
        return false;
    for (BaseClass base : c->bases())
        if (has_mutable_member(Type::of_class(base.base)))
            return true;
    bool found = false;
    for (Declaration d : c->members())
        if (auto member = d.as_data_member())
            found = found || member->is_mutable() ||
                    has_mutable_member(member->type());
    return found;
}

/* [class.temporary]/6, [abi:mangling-special]: a constant temporary a
   reference of static storage duration is bound to: an object of its own,
   local to the object file ([impl.clang] _ZGR, one per temporary) */
Optional<Lowering::ConstantAddress>
Lowering::constant_temporary(Expression materialized)
{
    if (!static_owner || !trivially_destructible(materialized.type()))
        return none_value;
    auto layout = context.layout(materialized.type());
    if (!layout || layout->size > image_limit)
        return none_value;
    StaticImage image;
    image.bytes.resize_zeroed(layout->size);
    if (!write_image(materialized.type(), materialized.operand(), 0, image))
        return none_value;
    return ConstantAddress{.symbol = back_end.defined_image(
                               temporary_name(), span_of(image.bytes),
                               layout->alignment, span_of(image.relocations),
                               materialized.type().is_const() &&
                                   !has_mutable_member(materialized.type()),
                               ObjectLinkage::Internal)};
}

/* the name of the next temporary of the static being initialized: _ZGR,
   the variable's name and _ ([abi:mangling-special-ctor-dtor]) */
const OwnedBuffer &Lowering::temporary_name()
{
    static_temporary_name.clear();
    common::Buffer *out = static_temporary_name.get();
    common::buffer_string_append(out, "_ZGR");
    const OwnedBuffer &name = static_owner->name;
    size_t skip = 0;
    if (name.size() > 2 && !memcmp(name.data(), "_Z", 2))
        skip = 2;
    if (!skip) {
        std::array<char, 16> length{};
        int n = snprintf(length.data(), length.size(), "%zu", name.size());
        common::buffer_append(out, length.data(), static_cast<size_t>(n));
    }
    common::buffer_append(out, name.data() + skip, name.size() - skip);
    /* <seq-id>: none, 0, 1, ... in base 36 */
    uint32_t k = static_owner->temporaries++;
    if (k) {
        std::array<char, 8> digits{};
        uint32_t n = 0;
        uint32_t rest = k - 1;
        do {
            digits[n++] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[rest % 36];
            rest /= 36;
        } while (rest);
        while (n)
            common::buffer_append(out, &digits[--n], 1);
    }
    common::buffer_string_append(out, "_");
    return static_temporary_name;
}

/* ... initialized by code: its object, destroyed at exit */
Value Lowering::static_temporary(Expression materialized, FunctionBuilder &b)
{
    if (auto constant = constant_temporary(materialized))
        return element_address(b.symbol_address(constant->symbol.reference()),
                               static_cast<uint64_t>(constant->addend), b);
    Type type = materialized.type();
    ObjectLayout layout = *context.layout(type);
    Symbol object = back_end.defined_bytes(
        temporary_name().data(), static_temporary_name.size(), layout.size,
        layout.alignment, ObjectLinkage::Internal);
    Value at = b.symbol_address(object.reference());
    initialize(type, materialized.operand(), at, true, b);
    register_destruction(type, materialized.where(), at, b);
    return at;
}

/* [basic.start.static]/2: the bytes of `v`'s initializer; none when it is
   not constant */
bool Lowering::constant_image(Variable v, const ObjectLayout &layout,
                              StaticImage &image)
{
    if (!v.initializer())
        return trivially_default_constructible(v.type());
    if (is_zero_initializer(*v.initializer()))
        return true;
    if (layout.size > image_limit)
        return false;
    image.bytes.resize_zeroed(layout.size);
    if (write_image(v.type(), *v.initializer(), 0, image))
        return true;
    image.bytes.resize(0);
    image.relocations.resize(0);
    return false;
}

/* the object of `v`, named `name`: its bytes, or zero ones when it is
   initialized by code (/2: "Constant initialization is performed if a
   variable ... is initialized by a constant initializer ... Otherwise ...
   zero-initialized"); whether code is to initialize it */
bool Lowering::define_object(Variable v, const OwnedBuffer &name,
                             ObjectLinkage linkage)
{
    ObjectLayout layout = *context.layout(v.type());
    StaticImage image;
    Restore<Optional<Variable>> active(defining, v);
    Restore<Optional<StaticOwner &>> outer(static_owner);
    StaticOwner owner;
    common::buffer_append(owner.name.get(), name.data(), name.size());
    static_owner = owner;
    bool constant = constant_image(v, layout, image);
    /* (made while its own initializer named it: `N n = {&n};`) */
    if (auto made = symbols[v.index()]) {
        if (!image.bytes.empty())
            back_end.object_image(*made, span_of(image.bytes),
                                  span_of(image.relocations));
        return !constant;
    }
    bool read_only = constant && v.type().is_const() &&
                     trivially_destructible(v.type()) && v.initializer() &&
                     !has_mutable_member(v.type());
    if (image.bytes.empty() && !read_only)
        symbols[v.index()] = back_end.defined_bytes(
            name.data(), name.size(), layout.size, layout.alignment, linkage);
    else {
        if (image.bytes.empty())
            image.bytes.resize_zeroed(layout.size);
        symbols[v.index()] = back_end.defined_image(
            name, span_of(image.bytes), layout.alignment,
            span_of(image.relocations), read_only, linkage);
    }
    return !constant;
}

ObjectLinkage Lowering::object_linkage(Variable v)
{
    if (v.has_internal_linkage())
        return ObjectLinkage::Internal;
    /* ([abi:vague]: a variable template's implicit specialization, a class
       template's static data member, in each unit that uses it) */
    /* [dcl.constexpr]/1: "A function or static data member declared with the
       constexpr or consteval specifier is implicitly an inline function or
       variable" */
    bool member = v.scope().owner() && v.scope().owner()->as_class();
    if (v.is_inline() || v.specialization() || v.instantiated_from() ||
        (member && v.is_constexpr()))
        return ObjectLinkage::Vague;
    return ObjectLinkage::External;
}

/* [basic.start]/1: a namespace-scope variable or static data member
   defined here */
void Lowering::variable(Variable v)
{
    /* [dcl.constexpr]/10: a constexpr variable's uses are its value: its
       object is made where one is needed (variable_symbol) */
    if (v.is_constexpr() && !v.specialization())
        return;
    /* [dcl.pre]/11: an extern declaration defines nothing (its symbol is
       made when it is read) */
    if (!v.is_defined() || v.binding() || symbols[v.index()])
        return;
    static_object(v);
}

void Lowering::static_object(Variable v)
{
    if (!context.layout(v.type())) {
        context.not_yet(v.where(), "basic.start.static",
                        "lowering a variable of this type");
        return;
    }
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(v);
    ObjectLinkage linkage = object_linkage(v);
    bool dynamic = define_object(v, name, linkage);
    if (!dynamic && trivially_destructible(v.type()))
        return;
    if (dynamic && v.is_constexpr()) {
        context.not_yet(v.where(), "basic.start.static",
                        "lowering this constexpr variable's object");
        return;
    }
    dynamic_initializers.append({.of = v,
                                 .object = *symbols[v.index()],
                                 .initialize = dynamic,
                                 .guarded = linkage == ObjectLinkage::Vague});
}

/* a function `void name()` of the back end's, local to the object file:
   its lowering's state is reset as function() does */
void Lowering::begin_generated()
{
    locals.clear();
    locals.resize_zeroed(context.next_declaration());
    lowered = none_value;
    result_object = none_value;
    static_locals.resize(0);
    live.resize(0);
    failed = false;
    this_value = none_value;
}

bool Lowering::end_generated(Symbol symbol, vir::Function &built, Location at,
                             FunctionBuilder &b)
{
    if (failed)
        return false;
    if (!b.is_terminated())
        b.return_void();
    if (!b.finish()) {
        context.not_yet(at, "implimits", "a function past a VIR limit");
        return false;
    }
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    back_end.function_body(symbol, built, named);
    return true;
}

/* [impl.clang]: `prefix`, the next `prefix`.1, .2, ... */
Symbol Lowering::generated_function(const char *prefix, uint32_t &made)
{
    std::array<char, 64> name{};
    int length = 0;
    if (made)
        length = snprintf(name.data(), name.size(), "%s.%u", prefix, made);
    else
        length = snprintf(name.data(), name.size(), "%s", prefix);
    made++;
    return back_end.defined_function(name.data(), static_cast<size_t>(length),
                                     true);
}

/* [basic.start.term]/3, [abi:dso-dtor]: the object of type `type` at `at`
   destroyed at exit: __cxa_atexit(destructor, object, &__dso_handle) */
void Lowering::register_destruction(Type type, Location where, Value at,
                                    FunctionBuilder &b)
{
    if (trivially_destructible(type))
        return;
    Symbol destructor;
    if (auto c = type.as_class()) {
        if (auto declared = c->provided_destructor())
            destructor = function_symbol(*declared);
        else
            destructor = implicit_member(*c, true);
    } else {
        /* [impl.clang] __cxx_global_array_dtor: the elements' */
        destructor =
            generated_function("__cxx_global_array_dtor", array_destructors);
        array_destroyers.append(
            {.symbol = destructor, .type = type, .at = where});
    }
    codegen::gen::Signature signature;
    signature.result(Scalar::I32);
    for (uint32_t i = 0; i < 3; i++)
        signature.parameter(Scalar::Ptr);
    if (!dso_handle)
        dso_handle = back_end.declared_object("__dso_handle", 12, Scalar::Ptr);
    std::array<Value, 3> arguments = {
        b.symbol_address(destructor.reference()), at,
        b.symbol_address(dso_handle->reference())};
    (void)b.call(
        b.symbol_address(runtime_function(RuntimeFunction::AtExit).reference()),
        signature, arguments.data(), 3, Scalar::I32, true);
}

Symbol Lowering::runtime_function(RuntimeFunction which)
{
    auto &slot = runtime_functions[static_cast<size_t>(which)];
    if (slot)
        return *slot;
    const char *name = "__cxa_atexit";
    if (which == RuntimeFunction::GuardAcquire)
        name = "__cxa_guard_acquire";
    else if (which == RuntimeFunction::GuardRelease)
        name = "__cxa_guard_release";
    slot = back_end.declared_function(name, strlen(name));
    return *slot;
}

/* the function of an array's destruction, given to __cxa_atexit */
void Lowering::array_destroyer(const ArrayDestroyer &d)
{
    AbiSignature abi;
    abi_signature(Type::fundamental(FundamentalType::Void), {}, false, true,
                  abi);
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), d.symbol.reference(),
                      abi.signature, back_end.windows());
    begin_generated();
    Value at = b.parameter(0, Scalar::Ptr);
    destroy(d.type, at, b);
    (void)end_generated(d.symbol, built, d.at, b);
}

/* the object of `v` initialized and its destruction registered */
void Lowering::initialize_static(Variable v, Symbol object, bool initialize_it,
                                 FunctionBuilder &b)
{
    Value at = b.symbol_address(object.reference());
    if (initialize_it) {
        uint32_t mark = live.size();
        if (auto initializer = v.initializer())
            initialize(v.type(), *initializer, at, true, b);
        else
            default_initialize(v.type(), at, b);
        end_full_expression(mark, b);
    }
    register_destruction(v.type(), v.where(), at, b);
}

/* [abi:guards]: `v`'s guard variable, eight bytes */
Symbol Lowering::guard_variable(const OwnedBuffer &name, ObjectLinkage linkage)
{
    OwnedBuffer guard;
    common::buffer_string_append(guard.get(), "_ZGV");
    size_t skip = 0;
    if (name.size() > 2 && !memcmp(name.data(), "_Z", 2))
        skip = 2;
    if (!skip) {
        std::array<char, 16> length{};
        int n = snprintf(length.data(), length.size(), "%zu", name.size());
        common::buffer_append(guard.get(), length.data(),
                              static_cast<size_t>(n));
    }
    common::buffer_append(guard.get(), name.data() + skip, name.size() - skip);
    return back_end.defined_bytes(guard.data(), guard.size(), 8, 8, linkage);
}

/* [basic.start.dynamic]/2: "the initialization of ... variables with
   ordered initialization is sequenced before ... the variables defined
   later in the translation unit"; [impl.clang] a __cxx_global_var_init
   each, called in order by _GLOBAL__sub_I_<the source file's name>, which
   .init_array runs before main (/5 allows it) */
void Lowering::dynamic_initialization(const char *main_path)
{
    if (dynamic_initializers.empty())
        return;
    codegen::gen::Signature signature;
    OwnedArray<Symbol> calls;
    /* [basic.start.dynamic]/3: in the order of the definitions (a
       namespace's members are visited together) */
    std::sort(dynamic_initializers.begin(), dynamic_initializers.end(),
              [&](const DynamicInitializer &x, const DynamicInitializer &y) {
                  return context.precedes(x.of.definition_where(),
                                          y.of.definition_where());
              });
    for (DynamicInitializer d : dynamic_initializers) {
        Symbol symbol =
            generated_function("__cxx_global_var_init", variable_initializers);
        vir::Function built{};
        codegen::gen::Signature own;
        FunctionBuilder b(&built, back_end.target(), symbol.reference(), own,
                          back_end.windows());
        begin_generated();
        StaticOwner owner;
        Mangler(context, owner.name.get()).symbol(d.of);
        Restore<Optional<StaticOwner &>> outer(static_owner);
        static_owner = owner;
        /* [basic.start.dynamic]/1: an inline variable's or a
           specialization's, once in the program ([abi:guards]) */
        if (d.guarded) {
            Value guard = b.symbol_address(
                guard_variable(owner.name, ObjectLinkage::Vague).reference());
            const codegen::gen::Place first = {
                .address = guard, .scalar = Scalar::U8, .align = 8};
            Label done_ = b.label();
            Label mine = b.label();
            b.branch_if(b.load(first), done_, mine);
            b.place(mine);
            b.store(first, b.integer(vir::Type::I32, 1));
            initialize_static(d.of, d.object, d.initialize, b);
            b.branch(done_);
            b.place(done_);
        } else {
            initialize_static(d.of, d.object, d.initialize, b);
        }
        if (end_generated(symbol, built, d.of.where(), b))
            calls.append(symbol);
    }
    OwnedBuffer name;
    common::buffer_string_append(name.get(), "_GLOBAL__sub_I_");
    const char *base = main_path;
    for (const char *p = base; *p; p++)
        if (*p == '/')
            base = p + 1;
    /* [impl.clang]: each character that cannot continue a pp-number
       ([lex.ppnumber]) replaced by _ */
    for (const char *p = base; *p; p++) {
        char k = *p;
        if (!((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z') ||
              (k >= '0' && k <= '9') || k == '_' || k == '.'))
            k = '_';
        common::buffer_append(name.get(), &k, 1);
    }
    Symbol start = back_end.start_function(name.data(), name.size());
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), start.reference(), signature,
                      back_end.windows());
    begin_generated();
    for (Symbol s : calls) {
        codegen::gen::Signature none;
        Value nothing;
        (void)b.call(b.symbol_address(s.reference()), none, &nothing, 0,
                     Scalar::I32, false);
    }
    (void)end_generated(start, built, dynamic_initializers[0].of.where(), b);
}

/* [stmt.dcl]/3: a block variable of static storage duration "is
   initialized the first time control passes through its declaration"; a
   constant initialization ([basic.start.static]/2) is done before, so it
   needs no guard.  [abi:guards]: the guard's first byte read with acquire
   semantics, then __cxa_guard_acquire, the initialization, the
   destructor's registration and __cxa_guard_release */
void Lowering::static_local(Variable v, FunctionBuilder &b)
{
    if (!context.layout(v.type())) {
        refuse(v.where(), "stmt.dcl", "lowering a static local of this type");
        return;
    }
    /* [abi:mangling-scope]: the static locals of its name before it in
       the function */
    uint32_t earlier = 0;
    for (Name seen : static_locals)
        if (seen == v.name())
            earlier++;
    static_locals.append(v.name());
    OwnedBuffer name;
    if (lowered)
        Mangler(context, name.get()).local_symbol(*lowered, v, earlier);
    /* ([abi:vague]: an inline function's is one object in the program) */
    ObjectLinkage linkage = ObjectLinkage::Internal;
    if (lowered && made_where_used(*lowered) &&
        !lowered->has_internal_linkage())
        linkage = ObjectLinkage::Vague;
    /* (a constructor's body is lowered twice, C1 and C2: one object) */
    Optional<StaticLocal> earlier_body;
    for (const StaticLocal &made : guarded_locals)
        if (made.of == v)
            earlier_body = made;
    if (!earlier_body) {
        if (symbols[v.index()])
            return;
        bool dynamic = define_object(v, name, linkage);
        if (linkage == ObjectLinkage::Internal)
            back_end.keep(*symbols[v.index()]);
        if (!dynamic && trivially_destructible(v.type()))
            return;
        earlier_body = StaticLocal{.of = v,
                                   .guard = guard_variable(name, linkage),
                                   .initialize = dynamic};
        guarded_locals.append(*earlier_body);
    }
    StaticLocal local = *earlier_body;
    Value guard = b.symbol_address(local.guard.reference());
    /* (the four bytes the first is in: the targets are little-endian) */
    Value seen =
        b.atomic_load({.address = guard, .scalar = Scalar::I32, .align = 4});
    Value first = b.binary(Binary::And, seen, b.integer(vir::Type::I32, 0xff),
                           false, false);
    Label unmade = b.label();
    Label mine = b.label();
    Label done_ = b.label();
    b.branch_if(first, done_, unmade);
    b.place(unmade);
    codegen::gen::Signature acquire;
    acquire.result(Scalar::I32);
    acquire.parameter(Scalar::Ptr);
    Value acquired =
        b.call(b.symbol_address(
                   runtime_function(RuntimeFunction::GuardAcquire).reference()),
               acquire, &guard, 1, Scalar::I32, true);
    b.branch_if(acquired, mine, done_);
    b.place(mine);
    StaticOwner owner;
    common::buffer_append(owner.name.get(), name.data(), name.size());
    {
        Restore<Optional<StaticOwner &>> outer(static_owner);
        static_owner = owner;
        initialize_static(v, *symbols[v.index()], local.initialize, b);
    }
    codegen::gen::Signature release;
    release.parameter(Scalar::Ptr);
    (void)b.call(
        b.symbol_address(
            runtime_function(RuntimeFunction::GuardRelease).reference()),
        release, &guard, 1, Scalar::I32, false);
    b.branch(done_);
    b.place(done_);
}

/* a variable of static storage duration's symbol: made by variable() or
   static_local(), or at its first use: an extern declaration's, a
   constexpr variable's, or one defined later; none for another variable */
Optional<Symbol> Lowering::variable_symbol(Variable v)
{
    if (auto made = symbols[v.index()])
        return made;
    if (v.storage_duration() != StorageDuration::Static)
        return none_value;
    if (!v.is_defined()) {
        auto layout = context.layout(v.type());
        if (!layout)
            return none_value;
        OwnedBuffer name;
        Mangler(context, name.get()).symbol(v);
        symbols[v.index()] = back_end.declared_bytes(
            name.data(), name.size(), layout->size, layout->alignment);
        return symbols[v.index()];
    }
    /* (its own initializer names it) */
    if (defining && *defining == v) {
        ObjectLayout layout = *context.layout(v.type());
        const OwnedBuffer &name = static_owner->name;
        symbols[v.index()] =
            back_end.defined_bytes(name.data(), name.size(), layout.size,
                                   layout.alignment, object_linkage(v));
        return symbols[v.index()];
    }
    /* (a block's: its declaration is lowered before its uses) */
    if (v.scope().owner() && v.scope().owner()->as_function())
        return none_value;
    static_object(v);
    return symbols[v.index()];
}

} // namespace cplusplus::sema2
