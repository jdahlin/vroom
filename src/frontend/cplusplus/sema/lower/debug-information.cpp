/*
 * debug-information.cpp: DebugInformation: the C types and symbols the code
 * generator writes -g's DWARF from (codegen/debug-unit.cpp).  A reference is
 * a pointer that says it is one, a class a struct whose members lie where
 * the class's layout put them.
 */
module;

#include <string_view>
#include <array>
#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Value;

/* the names in a name's template arguments: with every scope, and an inline
   namespace's, as clang's */
class DebugNaming final : public TypeNaming
{
  public:
    explicit DebugNaming(const Context &context) : context(context)
    {
    }
    void append(DiagnosticText &out, Declaration named) const override
    {
        if (auto owner = named.scope().outside_template_parameters().owner())
            append_scope_before(out, *owner);
        if (named.name() == Name(0) && !named.as_namespace())
            context.append_unnamed(out, named);
        else
            context.append_name(out, named.name());
        if (auto c = named.as_class())
            if (auto made = c->specialization())
                context.append_template_arguments(out, *made);
    }
    void append_scope(DiagnosticText &out, Declaration scope) const override
    {
        append(out, scope);
    }
    void append_referent(DiagnosticText &out, Type type, ConstantValue,
                         Declaration named, bool) const override
    {
        if (!type.as_reference())
            out.append("&");
        append(out, named);
    }

  private:
    const Context &context;
    void append_scope_before(DiagnosticText &out, Declaration owner) const
    {
        auto space = owner.as_namespace();
        if (!space && !owner.as_class())
            return;
        if (space && space->is_unnamed()) {
            if (auto around = owner.scope().owner())
                append_scope_before(out, *around);
            out.append("(anonymous namespace)");
        } else {
            append(out, owner);
        }
        out.append("::");
    }
};

DebugInformation::DebugInformation(Context &context, BackEnd &back_end)
    : context(context), unit(back_end.unit),
      enabled(cc::ast_builder_debugging(&back_end.unit)),
      keeps_variables(back_end.is_unoptimized())
{
}

/* ---- names ---- */

void DebugInformation::append_name(DiagnosticText &out,
                                   Declaration entity) const
{
    Name name = entity.name();
    if (name == Name(0))
        return;
    if (name.is_destructor())
        out.append("~");
    context.append_name(out, name);
    context.append_conversion_type(out, entity);
    Optional<Specialization> made;
    if (auto c = entity.as_class())
        made = c->specialization();
    else if (auto f = entity.as_function(); f && !f->is_constructor())
        made = f->specialization();
    else if (auto v = entity.as_variable())
        made = v->specialization();
    if (!made)
        return;
    DiagnosticText arguments;
    append_arguments(arguments, *made);
    auto c = entity.as_class();
    if (!c || arguments.size() <= Diagnostics::name_bound) {
        out.append(arguments);
        return;
    }
    /* (its symbol's name instead, which says what is twice there once) */
    OwnedBuffer encoding;
    SymbolName(context, encoding.get()).type_name(Type::of_class(*c));
    out.append("<");
    out.append(encoding.get()->p, encoding.get()->n);
    out.append(">");
}

void DebugInformation::append_arguments(DiagnosticText &out,
                                        Specialization of) const
{
    DebugNaming names(context);
    Restore<bool> whole(context.object_arguments_whole, true);
    Restore<Optional<const ShownArguments &>> all(context.shown, none_value);
    Restore<bool> as_debug_names(context.debug_names, true);
    Restore<Optional<const TypeNaming &>> naming(context.naming, names);
    context.append_template_arguments(out, of);
}

void DebugInformation::append_member_name(DiagnosticText &out,
                                          Declaration entity) const
{
    if (auto owner = entity.scope().outside_template_parameters().owner())
        if (auto around = owner->as_class()) {
            append_member_name(out, *around);
            out.append("::");
        }
    append_name(out, entity);
}

/* the namespaces around it, outermost first, "a::b", an unnamed one "?", an
   inline one "+b" */
void DebugInformation::append_namespaces(DiagnosticText &out,
                                         Declaration entity) const
{
    for (Optional<Scope> s = entity.scope(); s; s = s->enclosing()) {
        auto owner = s->owner();
        if (!owner || !owner->as_namespace())
            continue;
        append_namespaces(out, *owner);
        if (!out.empty())
            out.append("::");
        if (owner->as_namespace()->is_unnamed())
            out.append("?");
        if (owner->as_namespace()->is_inline())
            out.append("+");
        if (!owner->as_namespace()->is_unnamed())
            context.append_name(out, owner->name());
        return;
    }
}

/* ---- types ---- */

DebugInformation::RecordedType DebugInformation::recorded(Type type)
{
    RecordedType made = type_of(type, Described::Now);
    complete_named();
    return made;
}

void DebugInformation::complete_named()
{
    while (!named_only.empty()) {
        Class c = named_only[named_only.size() - 1];
        named_only.resize(named_only.size() - 1);
        complete(c);
    }
}

DebugInformation::RecordedType DebugInformation::type_of(Type type,
                                                         Described how)
{
    RecordedType made = unqualified_type(type, how);
    int qualifiers = 0;
    /* (an array's are its elements') */
    if (type.is_const() && !type.as_array())
        qualifiers |= cc::AstQualifierConst;
    if (type.is_volatile() && !type.as_array())
        qualifiers |= cc::AstQualifierVolatile;
    if (!qualifiers)
        return made;
    return cc::ast_builder_type_qualified(&unit, made, qualifiers);
}

DebugInformation::RecordedType DebugInformation::unqualified_type(Type type,
                                                                  Described how)
{
    /* (what is behind a pointer) */
    Described behind = Described::Later;
    if (how == Described::Named)
        behind = how;
    if (auto c = type.as_class())
        return class_type(*c, how);
    if (auto e = type.as_enumeration())
        return enumeration_type(*e);
    if (auto pointer = type.as_pointer())
        return cc::ast_builder_type_pointer(
            &unit, type_of(pointer->pointee(), behind));
    if (type.as_reference())
        return cc::ast_builder_type_pointer(
            &unit, type_of(type.without_reference(), behind));
    if (auto array = type.as_array()) {
        uint64_t bound = 0;
        if (array->has_bound())
            bound = array->bound();
        return cc::ast_builder_type_array(&unit, type_of(array->element(), how),
                                          bound, array->has_bound());
    }
    if (auto function = type.as_function_type())
        return function_type(*function, none_value, behind);
    if (auto member = type.as_member_pointer()) {
        if (points_to_member_function(type))
            return member_function_pointer();
        return cc::ast_builder_type_ptrdiff(&unit);
    }
    if (auto complex = type.as_complex())
        return cc::ast_builder_type_complex(&unit,
                                            type_of(complex->part(), how));
    if (auto vector = type.as_vector()) {
        RecordedType element = type_of(vector->element(), how);
        if (vector->is_extended())
            return cc::ast_builder_type_ext_vector(&unit, element,
                                                   vector->lanes());
        return cc::ast_builder_type_vector(&unit, element, vector->lanes());
    }
    if (auto atomic = type.as_atomic()) {
        RecordedType value = type_of(atomic->value(), how);
        /* (the back end's types have no _Atomic vector: described as the
           vector) */
        if (atomic->value().as_vector())
            return value;
        return cc::ast_builder_type_atomic(&unit, value);
    }
    if (type.as_block_pointer())
        return cc::ast_builder_type_pointer(
            &unit, cc::ast_builder_type_basic(cc::AstTypeKind::Void));
    return fundamental(type.fundamental_type());
}

DebugInformation::RecordedType DebugInformation::bytes(uint64_t count)
{
    return cc::ast_builder_type_array(
        &unit, cc::ast_builder_type_basic(cc::AstTypeKind::UnsignedChar), count,
        true);
}

DebugInformation::RecordedType
DebugInformation::character(uint32_t which, std::string_view name,
                            FundamentalType type)
{
    if (!characters[which])
        characters[which] = cc::ast_builder_type_debug_character(
            &unit, name.data(), name.size(), represented(type));
    return characters[which];
}

DebugInformation::RecordedType
DebugInformation::fundamental(FundamentalType which)
{
    /* (types of their own, which C's are other names of) */
    switch (which) {
    case FundamentalType::Char8T:
        return character(0, "char8_t", which);
    case FundamentalType::Char16T:
        return character(1, "char16_t", which);
    case FundamentalType::Char32T:
        return character(2, "char32_t", which);
    case FundamentalType::WcharT:
        return character(3, "wchar_t", which);
    default:
        return represented(which);
    }
}

/* the C type that `which` is represented as */
DebugInformation::RecordedType
DebugInformation::represented(FundamentalType which)
{
    /* by BasicType */
    static constexpr auto kinds =
        std::to_array<cc::AstTypeKind>({cc::AstTypeKind::Void,
                                        cc::AstTypeKind::Bool,
                                        cc::AstTypeKind::Char,
                                        cc::AstTypeKind::SignedChar,
                                        cc::AstTypeKind::UnsignedChar,
                                        cc::AstTypeKind::Short,
                                        cc::AstTypeKind::UnsignedShort,
                                        cc::AstTypeKind::Int,
                                        cc::AstTypeKind::UnsignedInt,
                                        cc::AstTypeKind::Long,
                                        cc::AstTypeKind::UnsignedLong,
                                        cc::AstTypeKind::LongLong,
                                        cc::AstTypeKind::UnsignedLongLong,
                                        cc::AstTypeKind::Int128,
                                        cc::AstTypeKind::Uint128,
                                        cc::AstTypeKind::Bfloat16,
                                        cc::AstTypeKind::Float16,
                                        cc::AstTypeKind::Float,
                                        cc::AstTypeKind::Double,
                                        cc::AstTypeKind::LongDouble,
                                        cc::AstTypeKind::Float128});
    static_assert(kinds.size() == static_cast<size_t>(BasicType::NullPointer));
    int target = cc::ast_builder_options(&unit)->target;
    BasicType basic = BasicType::None;
    if (is_bit_int(which))
        basic = bit_int_basic_type(bit_int_width(which),
                                   bit_int_is_unsigned(which));
    else
        basic = basic_type_of(which,
                              {.microsoft_abi = pp::target_is_windows(target),
                               .linux_arm64 = target == pp::PpLinuxAarch64,
                               .linux_x86_64 = target == pp::PpLinuxX8664});
    switch (basic) {
    case BasicType::NullPointer:
        return cc::ast_builder_type_pointer(
            &unit, cc::ast_builder_type_basic(cc::AstTypeKind::Void));
    case BasicType::VaList:
        return cc::ast_builder_type_va_list(&unit);
    case BasicType::VaListTag:
        return cc::ast_builder_type_va_list_tag(&unit);
    case BasicType::None: {
        /* (a wide _BitInt: DWARF has no name for one either) */
        uint64_t size = 1;
        if (auto layout = context.layout(Type::fundamental(which)))
            size = layout->size;
        return bytes(size);
    }
    default:
        return cc::ast_builder_type_basic(kinds[static_cast<size_t>(basic)]);
    }
}

DebugInformation::RecordedType
DebugInformation::function_type(FunctionType function,
                                Optional<RecordedType> object, Described how)
{
    OwnedArray<RecordedType> given;
    if (object)
        given.append(*object);
    for (Type parameter : function.parameter_types())
        given.append(type_of(parameter, how));
    return cc::ast_builder_type_function(
        &unit, type_of(function.return_type(), how), given.data(), given.size(),
        function.is_variadic());
}

/* [abi:member-function-pointers]: ptr and adj */
DebugInformation::RecordedType DebugInformation::member_function_pointer()
{
    if (pair_of_words)
        return pair_of_words;
    RecordedType word = cc::ast_builder_type_ptrdiff(&unit);
    pair_of_words = cc::ast_builder_type_record(&unit, "", 0, false);
    OwnedArray<Member> words;
    words.append({.type = word});
    words.append({.type = word, .bit_offset = 64});
    lay_out(pair_of_words, words, {.size = 16, .alignment = 8});
    return pair_of_words;
}

DebugInformation::RecordedType DebugInformation::enumeration_type(Enumeration e)
{
    enumerations.resize_zeroed(context.next_declaration());
    if (enumerations[e.index()])
        return enumerations[e.index()];
    OwnedArray<uint32_t> values;
    for (Enumerator each : e.enumerators()) {
        size_t length = 0;
        const char *name = context.spelling(each.name(), &length);
        values.append(cc::ast_builder_debug_enumerator(
            &unit, name, length, static_cast<int64_t>(each.value().low)));
    }
    DiagnosticText name;
    DiagnosticText namespaces;
    append_member_name(name, e);
    append_namespaces(namespaces, e);
    RecordedType made = cc::ast_builder_type_debug_enum(
        &unit, name.text(), name.size(), namespaces.text(), namespaces.size(),
        fundamental(e.underlying_type()), values.data(), values.size(),
        e.is_scoped());
    enumerations[e.index()] = made;
    return made;
}

DebugInformation::RecordedType DebugInformation::class_type(Class c,
                                                            Described how)
{
    classes.resize_zeroed(context.next_declaration());
    if (!classes[c.index()].type) {
        size_t length = 0;
        const char *identifier = "";
        if (!(c.name() == Name(0)))
            identifier = context.spelling(c.name(), &length);
        RecordedType made = cc::ast_builder_type_record(
            &unit, identifier, length, c.key() == ClassKey::Union);
        DiagnosticText name;
        DiagnosticText namespaces;
        append_member_name(name, c);
        append_namespaces(namespaces, c);
        cc::ast_builder_type_record_debug_name(&unit, made, name.text(),
                                               name.size(), namespaces.text(),
                                               namespaces.size());
        classes[c.index()].type = made;
        /* (_Atomic of it may be named before its members are described) */
        if (auto layout = context.layout(Type::of_class(c)))
            cc::ast_builder_type_record_set_size(&unit, made, layout->size,
                                                 layout->alignment);
        describe_children(c, made, false);
    }
    if (how == Described::Later && !classes[c.index()].awaited) {
        classes[c.index()].awaited = true;
        named_only.append(c);
    }
    if (how == Described::Now)
        complete(c);
    return classes[c.index()].type;
}

static cc::AstDebugKind reference_kind(Type type)
{
    auto reference = type.as_reference();
    if (!reference)
        return cc::AstDebugKind::Plain;
    if (reference->is_lvalue())
        return cc::AstDebugKind::Reference;
    return cc::AstDebugKind::RvalueReference;
}

DebugInformation::Member DebugInformation::data_member(DataMember member,
                                                       Name name)
{
    Member made{.type = type_of(member.type(), Described::Now),
                .kind = reference_kind(member.type()),
                .bit_offset = member.offset() * 8 + member.bit_shift()};
    if (!(name == Name(0)))
        made.name = context.spelling(name, &made.length);
    if (member.bit_width())
        made.bit_width = static_cast<int32_t>(member.bit_width());
    return made;
}

/* [expr.prim.lambda.capture]/10: the closure type's member for a capture is
   unnamed: it is told of by what it captures */
DebugInformation::Member DebugInformation::captured(const Capture &capture)
{
    Name name = capture.member.name();
    if (capture.kind.entity)
        name = capture.kind.entity->name();
    Member made = data_member(capture.member, name);
    if (capture.kind.object) {
        made.name = "this";
        made.length = 4;
    }
    return made;
}

/* its base classes and non-static data members, each at its place */
void DebugInformation::complete(Class c)
{
    auto layout = context.layout(Type::of_class(c));
    if (classes[c.index()].completed || !layout)
        return;
    classes[c.index()].completed = true;
    RecordedType made = classes[c.index()].type;
    OwnedArray<Member> members;
    for (BaseClass base : c.bases())
        if (!base.virtual_)
            members.append({.type = class_type(base.base, Described::Now),
                            .kind = cc::AstDebugKind::Base,
                            .bit_offset = base.offset * 8});
    if (auto closure = c.closure()) {
        for (auto i = closure->first_capture(); i;
             i = closure->next_capture(*i))
            members.append(captured(closure->capture(*i)));
    } else {
        for (Declaration d : c.members())
            if (auto member = d.as_data_member();
                member &&
                (!(member->name() == Name(0)) || member->anonymous_class()))
                members.append(data_member(*member, member->name()));
    }
    lay_out(made, members, *layout);
    virtual_bases(c, made);
    describe_children(c, made, true);
}

uint32_t DebugInformation::string(const DiagnosticText &text)
{
    return cc::ast_builder_debug_string(&unit, text.text(), text.size());
}

uint32_t DebugInformation::string(Name name)
{
    size_t length = 0;
    const char *text = context.spelling(name, &length);
    return cc::ast_builder_debug_string(&unit, text, length);
}

/* `name`: its parameter's, 0: none, as a pack's elements */
void DebugInformation::template_argument(OwnedArray<cc::AstDebugChild> &out,
                                         Specialization s, uint32_t i,
                                         uint32_t name)
{
    cc::AstDebugChild made{.kind = cc::AstDebugChildKind::TypeParameter,
                           .name = name};
    switch (s.argument(i).kind) {
    case TemplateArgumentKind::Type:
        made.type = type_of(s.argument_type(i), Described::Named);
        break;
    case TemplateArgumentKind::Value: {
        Type type = s.argument_type(i);
        made.type = type_of(type, Described::Named);
        made.kind = cc::AstDebugChildKind::ReferentParameter;
        if (type.is_integral() || type.as_enumeration()) {
            made.kind = cc::AstDebugChildKind::ValueParameter;
            uint64_t value = s.argument_value(i).low;
            made.low = static_cast<uint32_t>(value);
            made.high = static_cast<uint32_t>(value >> 32);
        }
        break;
    }
    case TemplateArgumentKind::Template: {
        made.kind = cc::AstDebugChildKind::TemplateParameter;
        DiagnosticText named;
        DebugNaming(context).append(named, s.argument_template(i));
        made.template_name = string(named);
        break;
    }
    case TemplateArgumentKind::Pack: {
        made.kind = cc::AstDebugChildKind::PackBegin;
        out.append(made);
        Specialization elements = s.elements(i);
        for (uint32_t k = 0; k < elements.argument_count(); k++)
            template_argument(out, elements, k, 0);
        out.append({.kind = cc::AstDebugChildKind::PackEnd});
        return;
    }
    case TemplateArgumentKind::Expression:
    case TemplateArgumentKind::DependentTemplate:
        return;
    }
    out.append(made);
}

void DebugInformation::template_arguments(OwnedArray<cc::AstDebugChild> &out,
                                          Specialization s)
{
    Template of = s.of();
    for (uint32_t i = 0; i < s.argument_count(); i++) {
        uint32_t name = 0;
        if (i < of.parameter_count())
            if (auto written = of.parameter(i).name)
                name = string(*written);
        template_argument(out, s, i, name);
    }
}

/* DWARF5 5.7.7: a static data member, with its value where the program made it
   a constant */
cc::AstDebugChild DebugInformation::static_member(Variable v)
{
    cc::AstDebugChild made{.kind = cc::AstDebugChildKind::StaticMember,
                           .name = string(v.name()),
                           .type = type_of(v.type(), Described::Named)};
    if (!v.type().is_integral() && !v.type().as_enumeration())
        return made;
    Optional<uint64_t> value;
    if (v.constant_state() == ConstantState::Constant) {
        value = v.constant_value();
    } else if (v.constant_state() == ConstantState::Unknown &&
               v.is_potentially_constant() && v.initializer()) {
        EvaluationResult found =
            Evaluator(context, {}).evaluate(*v.initializer());
        if (found.status == EvaluationStatus::Value)
            value = found.value.low;
    }
    if (value) {
        made.kind = cc::AstDebugChildKind::StaticConstant;
        made.low = static_cast<uint32_t>(*value);
        made.high = static_cast<uint32_t>(*value >> 32);
    }
    return made;
}

/* DWARF5 2.23, 5.3: its template arguments and (`whole`) once it is
   described, its typedefs and static data members, whose classes are only
   named by them */
void DebugInformation::describe_children(Class c, RecordedType made, bool whole)
{
    OwnedArray<cc::AstDebugChild> children;
    if (auto s = c.specialization())
        template_arguments(children, *s);
    if (whole) {
        for (Declaration d : c.members()) {
            auto alias = d.as_type_alias();
            if (alias && !alias->is_dependent())
                children.append({.kind = cc::AstDebugChildKind::Typedef,
                                 .name = string(d.name()),
                                 .type = type_of(*alias, Described::Named)});
            if (auto v = d.as_variable(); v && !v->type().is_dependent())
                children.append(static_member(*v));
        }
    }
    if (!children.empty())
        cc::ast_builder_type_record_debug_children(&unit, made, children.data(),
                                                   children.size());
}

/* a direct virtual base is where the virtual table says
   ([abi:vtable-components]) */
void DebugInformation::virtual_bases(Class c, RecordedType made)
{
    OwnedArray<uint32_t> places;
    for (BaseClass base : c.bases()) {
        if (!base.virtual_)
            continue;
        places.append(class_type(base.base, Described::Now));
        places.append(static_cast<uint32_t>(-vbase_entry(
            c, base.base,
            static_cast<uint32_t>(context.pointer_layout().size))));
    }
    if (!places.empty())
        cc::ast_builder_type_record_debug_virtual_bases(
            &unit, made, places.data(), places.size() / 2);
}

void DebugInformation::lay_out(RecordedType made,
                               const OwnedArray<Member> &members,
                               ObjectLayout layout)
{
    OwnedArray<RecordedType> types;
    OwnedArray<const char *> names;
    OwnedArray<size_t> lengths;
    OwnedArray<uint32_t> alignments;
    OwnedArray<uint8_t> packed;
    OwnedArray<int32_t> widths;
    for (const Member &member : members) {
        types.append(member.type);
        names.append(member.name);
        lengths.append(member.length);
        alignments.append(0);
        packed.append(0);
        widths.append(member.bit_width);
    }
    cc::ast_builder_type_record_complete(
        &unit, made, types.data(), names.data(), lengths.data(),
        alignments.data(), packed.data(), widths.data(), members.size());
    /* (the places C's rules gave them are not the class's) */
    for (uint32_t i = 0; i < members.size(); i++) {
        cc::ast_builder_type_record_debug_kind(&unit, made, i, members[i].kind,
                                               members[i].type);
        cc::ast_builder_type_record_set_offset(&unit, made, i,
                                               members[i].bit_offset);
    }
    cc::ast_builder_type_record_set_size(&unit, made, layout.size,
                                         layout.alignment);
}

/* ---- symbols ---- */

void DebugInformation::debug_type(uint32_t symbol, Type type)
{
    cc::ast_builder_symbol_debug_type(&unit, symbol, recorded(type));
    cc::ast_builder_symbol_debug_kind(&unit, symbol, reference_kind(type));
}

void DebugInformation::name_and_scope(Symbol made, Declaration entity)
{
    uint32_t symbol = made.reference();
    DiagnosticText name;
    append_name(name, entity);
    cc::ast_builder_symbol_debug_name(&unit, symbol, name.text(), name.size());
    if (auto owner = entity.scope().outside_template_parameters().owner())
        if (auto of = owner->as_class()) {
            cc::ast_builder_symbol_debug_class(&unit, symbol,
                                               recorded(Type::of_class(*of)));
            return;
        }
    DiagnosticText namespaces;
    append_namespaces(namespaces, entity);
    cc::ast_builder_symbol_debug_scope(&unit, symbol, namespaces.text(),
                                       namespaces.size());
}

void DebugInformation::object(Symbol made, Variable v, Optional<Symbol> within)
{
    if (!enabled)
        return;
    if (v.symbol_attributes().no_debug.asked) {
        cc::ast_builder_symbol_flags_add(&unit, made.reference(),
                                         cc::AstSymbolFlagNodebug);
        return;
    }
    name_and_scope(made, v);
    debug_type(made.reference(), v.type());
    if (within)
        cc::ast_builder_symbol_debug_owner(&unit, made.reference(),
                                           within->reference());
}

/* ---- functions ---- */

void DebugInformation::event(uint32_t kind, uint32_t payload)
{
    if (shown)
        events.append(kind << 28 | payload);
}

void DebugInformation::begin(Symbol made, bool shown_)
{
    building = made;
    shown = enabled && shown_;
    this_type = none_value;
    parameters.clear();
    events.clear();
    if (enabled && !shown)
        cc::ast_builder_symbol_flags_add(&unit, made.reference(),
                                         cc::AstSymbolFlagNodebug);
}

uint32_t DebugInformation::local(const char *name, size_t length, Type type,
                                 bool parameter)
{
    if (!shown)
        return 0;
    uint32_t flags = 0;
    if (parameter)
        flags = cc::AstSymbolFlagParameter;
    uint32_t made = cc::ast_builder_symbol(&unit, cc::AstSymbolKind::Variable,
                                           name, length, recorded(type),
                                           cc::AstStorageClass::Auto, flags, 1);
    cc::ast_builder_symbol_debug_kind(&unit, made, reference_kind(type));
    if (parameter)
        parameters.append(made);
    return made;
}

/* (the variable an element of a tuple-like class is held in is what the
   structured binding names, [dcl.struct.bind]/4) */
uint32_t DebugInformation::local(Variable v, bool parameter)
{
    Name name = v.name();
    if (auto binding = v.held_binding())
        name = binding->name();
    if (name == Name(0) || !shown || v.symbol_attributes().no_debug.asked)
        return 0;
    size_t length = 0;
    const char *text = context.spelling(name, &length);
    /* [dcl.struct.bind]/1: the object the bindings are of has no name (which
       part of it each is, is not told of yet) */
    if (text[0] == '[')
        return 0;
    return local(text, length, v.type(), parameter);
}

/* `symbol` is in the slot `at`, or where any address `at` says: at -O0 kept
   in a slot for a debugger, above it not known.  With -g or without, so that
   the code is the same */
void DebugInformation::slot(uint32_t symbol, Value at, bool indirect,
                            FunctionBuilder &b)
{
    if (symbol)
        event(codegen::gen::debug_event::Local, symbol);
    if (!indirect) {
        b.describe(at, symbol, keeps_variables);
        return;
    }
    if (!keeps_variables)
        return;
    Value held = b.slot(8, 8);
    b.describe(held, symbol, true, true);
    b.store({.address = held, .scalar = codegen::gen::Scalar::Ptr, .align = 8},
            at);
}

void DebugInformation::object_parameter(Class of, CvQualifiers qualifiers,
                                        Value value, FunctionBuilder &b)
{
    if (!shown && !keeps_variables)
        return;
    uint32_t symbol = 0;
    if (shown) {
        Type pointer =
            context.pointer_to(Type::of_class(of).qualified(qualifiers));
        symbol = local("this", 4, pointer, true);
        cc::ast_builder_symbol_debug_name(&unit, symbol, "this", 4);
        this_type = recorded(pointer);
    }
    if (!keeps_variables) {
        event(codegen::gen::debug_event::Local, symbol);
        b.describe_value(value, symbol);
        return;
    }
    Value held = b.slot(8, 8);
    slot(symbol, held, false, b);
    b.store({.address = held, .scalar = codegen::gen::Scalar::Ptr, .align = 8},
            value);
}

void DebugInformation::parameter(Type type)
{
    (void)local("", 0, type, true);
}

void DebugInformation::parameter(Variable v, Value at, bool indirect,
                                 FunctionBuilder &b)
{
    slot(local(v, true), at, indirect, b);
}

void DebugInformation::define(Function f, Location where)
{
    if (!shown)
        return;
    uint32_t symbol = (*building).reference();
    name_and_scope(*building, f);
    cc::ast_builder_symbol_debug_type(
        &unit, symbol,
        function_type(*context.type_of(f).as_function_type(), this_type,
                      Described::Later));
    complete_named();
    /* (a body for the calls here alone, whose symbol is another unit's, is
       not defined) */
    if (cc::ast_builder_symbol_is_defined(&unit, symbol))
        cc::ast_builder_symbol_define(&unit, symbol, parameters.data(),
                                      parameters.size(),
                                      context.source_location(where));
}

void DebugInformation::variable(Variable v, Value at, bool indirect,
                                FunctionBuilder &b)
{
    slot(local(v, false), at, indirect, b);
}

void DebugInformation::reported_at(Location where, FunctionBuilder &b)
{
    if (!shown)
        b.location(context.source_location(where));
}

void DebugInformation::place(Location where, FunctionBuilder &b)
{
    if (!shown)
        return;
    SourceLocation at = context.source_location(where);
    b.location(at);
    event(codegen::gen::debug_event::Position, at);
}

void DebugInformation::finish(codegen::gen::NamedBlocks &named)
{
    for (uint32_t each : events)
        named.debug_events.push_back(each);
}

} // namespace cplusplus::sema

} // extern "C++"
