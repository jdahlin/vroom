/*
 * claims.cpp: what analysis decided, a line each: -fcxx-dump=
 * declaration-claims, lookup-claims and layout-claims (dump/dump.h).  Written after a refusal too: the declarations analysed
 * have their claims.  What no row can say (a class's type by name, a
 * template's pattern) has none.
 */
module;

#include <string_view>
#include <initializer_list>
#include <stddef.h>

module cplusplus;

import :internal;
import :context;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

namespace
{

bool write_type(Type type, common::Buffer *out);

/* `name`<T> */
bool write_wrapped(const char *name, Type operand, common::Buffer *out)
{
    print(out, "::vcc_claim::", name, "<");
    if (!write_type(operand, out))
        return false;
    print(out, ">");
    return true;
}

bool write_function(FunctionType function, common::Buffer *out)
{
    print(out, "::vcc_claim::function<");
    if (!write_type(function.return_type(), out))
        return false;
    print(out, "(");
    const char *separator = "";
    for (Type parameter : function.parameter_types()) {
        print(out, separator);
        separator = ", ";
        if (!write_type(parameter, out))
            return false;
    }
    if (function.is_variadic())
        print(out, separator, "...");
    print(out, ")");
    FunctionQualifiers of = function.qualifiers();
    if (of.cv.const_)
        print(out, " const");
    if (of.cv.volatile_)
        print(out, " volatile");
    if (of.ref == RefQualifier::Lvalue)
        print(out, " &");
    if (of.ref == RefQualifier::Rvalue)
        print(out, " &&");
    if (function.is_noexcept())
        print(out, " noexcept");
    print(out, ">");
    return true;
}

bool write_unqualified(Type type, common::Buffer *out)
{
    if (auto pointer = type.as_pointer())
        return write_wrapped("pointer_to", pointer->pointee(), out);
    if (auto reference = type.as_reference()) {
        const char *name = "rvalue_reference_to";
        if (reference->is_lvalue())
            name = "lvalue_reference_to";
        return write_wrapped(name, reference->referred(), out);
    }
    if (auto function = type.as_function_type())
        return write_function(*function, out);
    FundamentalType which = type.fundamental_type();
    if (which == FundamentalType::None)
        return false;
    if (is_bit_int(which)) {
        if (bit_int_is_unsigned(which))
            print(out, "unsigned ");
        print(out, "_BitInt(", bit_int_width(which), ")");
        return true;
    }
    print(out, fundamental_type_name(which));
    return true;
}

bool write_type(Type type, common::Buffer *out)
{
    /* [basic.type.qualifier]/3: an array's qualifiers are its elements' */
    if (auto array = type.as_array()) {
        if (type.is_dependent() || array->is_variable())
            return false;
        if (!array->has_bound())
            return write_wrapped("array_of_unknown_bound", array->element(),
                                 out);
        print(out, "::vcc_claim::array_of<");
        if (!write_type(array->element(), out))
            return false;
        print(out, ", (", array->bound(), ")>");
        return true;
    }
    const CvQualifiers cv = type.qualifiers();
    if (cv.const_)
        print(out, "::vcc_claim::const_<");
    if (cv.volatile_)
        print(out, "::vcc_claim::volatile_<");
    /* (the claims have no spelling of __unaligned and address_space) */
    if (cv.unaligned_ || cv.space)
        return false;
    if (cv.restrict_)
        print(out, "::vcc_claim::restrict_<");
    if (!write_unqualified(type.unqualified(), out))
        return false;
    for (bool wrapped : {cv.const_, cv.volatile_, cv.restrict_})
        if (wrapped)
            print(out, ">");
    return true;
}

/* LINE:COLUMN of a place, after its file */
void write_place(const SourceReader &source, Location at, const char *between,
                 common::Buffer *out)
{
    SourcePosition position = source.position(at);
    print(out, position.file_name, between, position.line, ":",
          position.column);
}

/* the name as written; nothing for an unnamed entity's */
void write_name(const SourceReader &source, Name name, common::Buffer *out)
{
    if (name.packed() == 0)
        return;
    size_t length = 0;
    const char *text = source.spelling(name, &length);
    /* (the claims' names are one token) */
    /* (a literal operator's claim is by its keyword, as the other
       analysis's) */
    if (name.is_literal_operator()) {
        print(out, "operator");
        return;
    }
    if (name.is_allocation())
        length = 8; /* operator */
    if (name.is_destructor())
        print(out, "~");
    common::buffer_append(out, text, length);
}

/* the declaration was made from a template's: written once, claimed for
   the pattern alone */
bool is_instantiated(Declaration d)
{
    /* (a member of a specialization is made with it, whatever its kind) */
    for (Optional<Scope> s = d.scope(); s && s->kind() == ScopeKind::Class;
         s = s->enclosing())
        if (s->owner()->as_class()->specialization())
            return true;
    if (d.instantiated_from())
        return true;
    if (auto function = d.as_function())
        return function->is_implicit() || function->inherited_from() ||
               function->specialization().has_value();
    if (auto variable = d.as_variable())
        return variable->specialization().has_value();
    if (auto class_ = d.as_class())
        return class_->specialization().has_value();
    return false;
}

/* a variable the implementation declares: [dcl.struct.bind]/1's ("[]") or one
   without a name at all */
bool is_unnamed_variable(const SourceReader &source, Variable v)
{
    if (v.name() == Name(0))
        return true;
    size_t length = 0;
    const char *text = source.spelling(v.name(), &length);
    return length && text[0] == '[';
}

const char *lookup_kind(DeclarationKind kind)
{
    switch (kind) {
    case DeclarationKind::Variable:
        return "variable";
    case DeclarationKind::Function:
        return "function";
    case DeclarationKind::Enumerator:
        return "enumerator";
    case DeclarationKind::Class:
        return "class";
    case DeclarationKind::Enumeration:
        return "enumeration";
    case DeclarationKind::TypeAlias:
        return "typedef";
    case DeclarationKind::Namespace:
    case DeclarationKind::Template:
    case DeclarationKind::DataMember:
    case DeclarationKind::Property:
    case DeclarationKind::TemplateParameter:
    case DeclarationKind::Using:
    case DeclarationKind::UnresolvedUsing:
    case DeclarationKind::StaticAssert:
    case DeclarationKind::BaseUsing:
    case DeclarationKind::Friend:
        break;
    }
    return "other";
}

/* a class's name as clang's record layouts write it, its scopes first;
   false when clang writes one this does not (an unnamed one's place, a
   specialization's arguments, a class nested in a local one) */
bool write_class_name(const SourceReader &source, Declaration d,
                      common::Buffer *out)
{
    if (is_instantiated(d) || d.name().packed() == 0)
        return false;
    Optional<Scope> scope = d.scope();
    if (scope && !scope->is_global() && !scope->is_block()) {
        auto owner = scope->owner();
        if (!owner || !write_class_name(source, *owner, out))
            return false;
        auto namespace_ = owner->as_namespace();
        if (!namespace_ || !namespace_->is_inline())
            print(out, "::");
    }
    auto namespace_ = d.as_namespace();
    if (!namespace_ || !namespace_->is_inline())
        write_name(source, d.name(), out);
    return true;
}

void write_base_claim(const SourceReader &source, BaseClass base,
                      common::Buffer *out)
{
    print(out, "base\t", static_cast<unsigned long long>(base.offset), "\t");
    write_class_name(source, base.base, out);
    print(out, "\n");
}

/* [class.bit]/2: the unnamed bit-fields written before `member` (all that
   are left, given none), as rows of no name */
void write_unnamed_claims(Class c, Optional<UnnamedBitFieldIndex> &cursor,
                          Optional<DataMember> member, common::Buffer *out)
{
    while (cursor) {
        auto at = cursor;
        UnnamedBitField field = c.next_unnamed_bit_field(at);
        if (member && member->index().precedes(field.before))
            break;
        cursor = at;
        print(out, "bits\t", static_cast<unsigned long long>(field.bit_offset),
              "\t", unsigned{field.width}, "\t\n");
    }
}

} // namespace

/* FILE - - KIND NAME CLAIM LINE:COLUMN: an entity's type */
void Context::write_declaration_claims(common::Buffer *out)
{
    OwnedBuffer claim;
    for (DeclarationIndex i : storage.declarations.indexes()) {
        const Declaration d(storage, i);
        const char *kind = "object";
        Optional<Type> type;
        if (auto variable = d.as_variable()) {
            /* [dcl.struct.bind]: the unnamed variable of the bindings */
            if (variable->binding() || is_unnamed_variable(*this, *variable))
                continue;
            type = variable->type();
            /* [dcl.array]/8: the bound its initializer gives it, which was
               refused */
            auto array = type->as_array();
            if (variable->is_defined() && array && !array->has_bound())
                continue;
        } else if (auto function = d.as_function()) {
            if (function->is_noreturn() || function->is_refused() ||
                function->parameters().exception_state() !=
                    ExceptionState::Known)
                continue;
            type = function_type(function->return_type(),
                                 function->declared_parameters());
            kind = "function";
        } else if (auto member = d.as_data_member()) {
            type = member->type();
        } else if (auto alias = d.as_type_alias()) {
            type = *alias;
            kind = "type";
        }
        claim.clear();
        if (!type || is_instantiated(d) || d.name().packed() == 0 ||
            type->is_dependent() || !write_type(*type, claim.get()))
            continue;
        print(out, position(d.where()).file_name, "\t-\t-\t", kind, "\t");
        write_name(*this, d.name(), out);
        print(out, "\t");
        common::buffer_append(out, claim.data(), claim.size());
        SourcePosition at = position(d.where());
        print(out, "\t", at.line, ":", at.column, "\n");
    }
}

/* FILE LINE:COLUMN NAME KIND FILE:LINE:COLUMN: the entity a name in an
   expression denotes, overloads resolved */
void Context::write_lookup_claims(common::Buffer *out)
{
    for (ExpressionIndex i : storage.expressions.indexes()) {
        const Expression e(storage, i);
        if (e.kind() != ExpressionKind::Name &&
            e.kind() != ExpressionKind::Call &&
            e.kind() != ExpressionKind::MemberCall &&
            e.kind() != ExpressionKind::Member &&
            e.kind() != ExpressionKind::Enumerator)
            continue;
        auto named = e.declaration();
        if (!named || named->name().packed() == 0)
            continue;
        write_place(*this, e.where(), "\t", out);
        print(out, "\t");
        write_name(*this, named->name(), out);
        print(out, "\t", lookup_kind(named->kind()), "\t");
        write_place(*this, named->where(), ":", out);
        print(out, "\n");
    }
}

/* FILE:LINE:COLUMN of every declaration there is: a lookup that did not
   find one of the others is a refusal's consequence */
void Context::write_declared_places(common::Buffer *out)
{
    for (DeclarationIndex i : storage.declarations.indexes()) {
        write_place(*this, Declaration(storage, i).where(), ":", out);
        print(out, "\n");
    }
}

/* record PLACE NAME SIZE DSIZE ALIGN, then its subobjects by offset */
void Context::write_layout_claims(common::Buffer *out)
{
    OwnedBuffer name;
    for (DeclarationIndex i : storage.declarations.indexes()) {
        const Declaration d(storage, i);
        auto c = d.as_class();
        name.clear();
        /* (a class with a refused or ill-formed member is laid out without
           it, and a pattern's is none) */
        if (!c || !c->is_defined() || !c->alignment() ||
            c->has_lost_members() || c->has_failed_member() || d.is_pattern() ||
            !write_class_name(*this, d, name.get()))
            continue;
        print(out, "record\t");
        write_place(*this, d.where(), ":", out);
        print(out, "\t");
        common::buffer_append(out, name.data(), name.size());
        print(out, "\t", static_cast<unsigned long long>(c->size()), "\t",
              static_cast<unsigned long long>(c->data_size()), "\t",
              c->alignment(), "\n");
        bool own_pointer = c->is_dynamic();
        if (microsoft_layout())
            own_pointer = c->has_leading_table_pointer();
        if (own_pointer && !c->primary_base())
            print(out, "vptr\t0\n");
        if (microsoft_layout() && c->has_virtual_bases())
            print(out, "vbptr\t", c->base_table_pointer(), "\n");
        /* the old rows' order: the non-virtual direct bases by offset,
           declaration order among equal ones; the members; the virtual
           bases as constructed */
        OwnedArray<BaseClass> bases;
        for (BaseClass base : c->bases()) {
            if (base.virtual_)
                continue;
            bases.append(base);
            for (size_t k = bases.size() - 1;
                 k > 0 && bases[k - 1].offset > base.offset; k--) {
                bases[k] = bases[k - 1];
                bases[k - 1] = base;
            }
        }
        for (BaseClass base : bases)
            write_base_claim(*this, base, out);
        auto unnamed = c->first_unnamed_bit_field();
        for (Declaration member : c->members()) {
            auto field = member.as_data_member();
            if (!field)
                continue;
            write_unnamed_claims(*c, unnamed, *field, out);
            if (field->bit_width())
                print(out, "bits\t",
                      static_cast<unsigned long long>(field->offset() * 8 +
                                                      field->bit_shift()),
                      "\t", unsigned{field->declared_bit_width()}, "\t");
            else
                print(out, "field\t",
                      static_cast<unsigned long long>(field->offset()), "\t");
            write_name(*this, field->name(), out);
            print(out, "\n");
        }
        write_unnamed_claims(*c, unnamed, none_value, out);
        OwnedArray<Class> constructed;
        construction_order(*c, constructed);
        for (Class v : constructed) {
            BaseClass base = *c->virtual_base(v);
            if (base.construction_displacement)
                print(out, "vtordisp\t",
                      static_cast<unsigned long long>(base.offset - 4), "\n");
            write_base_claim(*this, base, out);
        }
    }
}

} // namespace cplusplus::sema2

} // extern "C++"
