/*
 * uuidof.cpp: [ext:microsoft_uuidof] __uuidof, the GUID that
 * __declspec(uuid("...")) gives a class or enumeration.
 *
 *     microsoft-uuidof-expression:
 *         __uuidof ( type-id )
 *         __uuidof ( expression )
 *
 * It names an object of the implementation's, one for each GUID in the
 * program: a constant of the program's own `struct _GUID` (<guiddef.h>), whose
 * symbol is the GUID's (_GUID_00000000_0000_0000_c000_000000000046).  The
 * expression is that variable's name, so constant evaluation, template
 * arguments and lowering see nothing new; only in a template, of a dependent
 * operand, is it a node of its own.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;
import :rules_declaration;
import :rules_template;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema2
{
namespace
{

/* the GUIDs of a type: the first found, and whether there is another */
struct FoundGuids {
    Optional<Name> name;
    bool several = false;
    void add(Name found)
    {
        several = several || (name && !(*name == found));
        name = found;
    }
};

/* the GUID of `entity`'s own declaration, or of the member of a template it
   is instantiated from */
Optional<Name> own_guid(Declaration entity)
{
    Optional<Name> guid = entity.symbol_attributes().guid;
    for (auto from = entity.instantiated_from(); from && !guid;
         from = from->instantiated_from())
        guid = from->symbol_attributes().guid;
    return guid;
}

void find_guids(const Context &context, Type type, FoundGuids &found);

/* those of a template-id's type arguments, a pack's too (cl.exe's; clang
   passes a pack over) */
void find_guids(const Context &context, Specialization arguments,
                FoundGuids &found)
{
    for (TemplateArgument argument : arguments.arguments()) {
        if (argument.kind == TemplateArgumentKind::Type)
            find_guids(context, context.bound_type(argument.type), found);
        else if (argument.kind == TemplateArgumentKind::Pack)
            find_guids(context, context.specialization(argument.pack()), found);
    }
}

/* [impl.msvc]: a class's or enumeration's own GUID, through one pointer or
   reference or an array; else the one its template arguments have */
void find_guids(const Context &context, Type type, FoundGuids &found)
{
    if (auto pointer = type.as_pointer())
        type = pointer->pointee();
    else if (auto reference = type.as_reference())
        type = reference->referred();
    else
        while (auto array = type.as_array())
            type = array->element();
    if (auto enumeration = type.as_enumeration())
        if (auto own = own_guid(*enumeration))
            found.add(*own);
    auto c = type.as_class();
    if (!c)
        return;
    if (auto own = own_guid(*c))
        found.add(*own);
    else if (auto made = c->specialization())
        find_guids(context, *made, found);
}

/* the 32 digits of "_GUID_XXXXXXXX_XXXX_XXXX_XXXX_XXXXXXXXXXXX" */
class GuidDigits
{
  public:
    explicit GuidDigits(const char *name) : next(name + strlen("_GUID_"))
    {
    }
    /* the number the next `bytes` bytes write, the most significant first */
    uint64_t number(uint64_t bytes)
    {
        uint64_t value = 0;
        for (uint64_t left = 2 * bytes; left; next++) {
            if (*next == '_')
                continue;
            int digit = *next - '0';
            if (*next >= 'a')
                digit = *next - 'a' + 10;
            value = value * 16 + static_cast<uint64_t>(digit);
            left--;
        }
        return value;
    }

  private:
    const char *next;
};

} // namespace

Analysed<Expression> ExpressionRules::uuidof(MicrosoftUuidofExpression written)
{
    Location at = context.location(written);
    SyntaxElement operand = syntax::uuidof_operand(written);
    if (!operand.is_token() && TypeId::accepts(operand.kind())) {
        auto type = DeclarationRules(context).type_id(operand);
        if (!type)
            return type.failure();
        return guid_of(at, *type, none_value);
    }
    Deeper unevaluated(context.within.unevaluated);
    auto value = expression(operand);
    if (!value)
        return value.failure();
    return guid_of(at, value->type(), *value);
}

Analysed<Expression> ExpressionRules::guid_of(Location at, Type type,
                                              Optional<Expression> operand)
{
    Optional<Class> guid;
    if (auto found =
            context.lookup_in(context.global_scope(), context.name_of("_GUID"))
                .first())
        guid = found->as_class();
    if (!guid || !Type::of_class(*guid).is_complete())
        return context.ill_formed(at, "ext:microsoft_uuidof",
                                  "you need to include <guiddef.h> before "
                                  "using the '__uuidof' operator");
    if (type.is_dependent() || (operand && operand->is_type_dependent()))
        return new (context) TypeIdentity(at, context.dependent_type(), type,
                                          operand, false, true);
    FoundGuids found;
    bool zero = operand && operand->is_null_pointer_constant();
    if (operand && !zero && type.is_integral()) {
        auto value = ConstantExpressionRules(context).evaluate(
            *operand, ConstantExpressionRules::Report::Nothing);
        if (!value)
            return value.failure();
        zero = *value && **value == ConstantValue{};
    }
    /* (__uuidof(0) and __uuidof(nullptr): the GUID of zeros) */
    if (zero)
        found.add(
            context.name_of("_GUID_00000000_0000_0000_0000_000000000000"));
    else
        find_guids(context, type, found);
    if (!found.name)
        return context.ill_formed(at, "ext:microsoft_uuidof",
                                  "cannot call operator __uuidof on a type "
                                  "with no GUID");
    if (found.several)
        return context.ill_formed(at, "ext:microsoft_uuidof",
                                  "cannot call operator __uuidof on a type "
                                  "with multiple GUIDs");
    auto object = guid_object(at, *guid, *found.name);
    if (!object)
        return object.failure();
    return new (context) VariableName(at, *object);
}

/* (<guiddef.h>'s: unsigned long Data1; unsigned short Data2, Data3; unsigned
   char Data4[8]) */
Analysed<Variable> ExpressionRules::guid_object(Location at, Class guid,
                                                Name name)
{
    if (auto made = context.hidden_variable(context.global_scope(), name))
        return *made;
    size_t length = 0;
    GuidDigits digits(context.spelling(name, &length));
    ScratchFrame<Expression> elements(context.scratch);
    Type type = Type::of_class(guid);
    for (Declaration d : guid.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Type element = member->type();
        auto array = element.as_array();
        if (array)
            element = array->element();
        if (!element.is_integral() || member->bit_width())
            break;
        uint64_t size = context.layout(element)->size;
        uint64_t count = 1;
        if (array)
            count = array->bound();
        if (size * count > 8)
            break;
        Optional<Expression> value;
        if (array) {
            ScratchFrame<Expression> values(context.scratch);
            for (uint64_t i = 0; i < count; i++)
                values.append(new (context) LiteralExpression(
                    at, element, digits.number(size),
                    LiteralCategory::Integer));
            value = Expression(
                new (context) ArrayInitialization(at, member->type(), values));
        } else {
            value = Expression(new (context) LiteralExpression(
                at, element, digits.number(size), LiteralCategory::Integer));
        }
        elements.append(*value);
    }
    if (elements.size() != 4 || context.layout(type)->size != 16)
        return context.ill_formed(at, "ext:microsoft_uuidof",
                                  "'{}' is not the structure of <guiddef.h>",
                                  type);
    Variable made = context.declare_hidden_variable(
        context.global_scope(), at, name, type.qualified({.const_ = true}),
        {.duration = StorageDuration::Static,
         .constexpr_ = true,
         .defined = true,
         .inline_ = true});
    context.initialize_variable(
        made, new (context) AggregateInitialization(at, guid, elements));
    made.add_symbol_attributes(context, {.asm_label = name, .guid = name});
    return made;
}

} // namespace cplusplus::sema2

} // extern "C++"
