/*
 * operator-function.cpp: [over.oper] Overloaded operators and [over.literal]
 * User-defined literals: the unqualified-ids that begin with operator
 * ([expr.prim.id.unqual]), with [class.conv.fct]'s conversion-function-id
 * (conversion-function.cpp).
 *
 *     operator-function-id:
 *         operator operator
 *
 *     operator: one of
 *         new delete new[] delete[] co_await () [] -> ->*
 *         ~ ! + - * / % ^ &
 *         | = += -= *= /= %= ^= &=
 *         |= == != < > <= >= <=> &&
 *         || << >> <<= >>= ++ -- ,
 *
 *     literal-operator-id:
 *         operator string-literal identifier
 *         operator user-defined-string-literal
 *
 * [over.oper]/1: "Both the unary and binary forms of + - * & can be
 * overloaded"; "The following operators cannot be overloaded: . .* :: ?:".
 * A template-id of an operator-function-id or literal-operator-id is P7's.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "common/span.h"

namespace cplusplus
{

uint32_t semantic_analysis::operator_name(preprocessing_op_or_punc op)
{
    size_t at = static_cast<size_t>(op);
    while (operator_names.size() <= at)
        operator_names.append(0);
    if (operator_names[at])
        return operator_names[at];
    const char *rest = preprocessing_op_or_punc_spelling(op);
    if (op == preprocessing_op_or_punc::LEFT_PARENTHESIS)
        rest = "()";
    else if (op == preprocessing_op_or_punc::LEFT_BRACKET)
        rest = "[]";
    operator_names[at] = operator_identifier(rest, strlen(rest));
    return operator_names[at];
}

uint32_t semantic_analysis::operator_identifier(const char *rest,
                                                size_t length) const
{
    /* the spelling operator@, which no identifier has */
    owned_buffer spelling;
    common::buffer_string_append(spelling.get(), "operator");
    common::buffer_append(spelling.get(), rest, length);
    return tokens.pp.identifier(spelling.data(), spelling.size()) + 1;
}

uint32_t
semantic_analysis::allocation_function_name(allocation_function kind) const
{
    const char *rest = " new";
    switch (kind) {
    case allocation_function::new_array:
        rest = " new[]";
        break;
    case allocation_function::delete_:
        rest = " delete";
        break;
    case allocation_function::delete_array:
        rest = " delete[]";
        break;
    default:
        break;
    }
    return operator_identifier(rest, strlen(rest));
}

/* [over.oper]/1: the name an operator-function-id of declarator d gives
   its `operator` token when the declaration is held without being analysed
   (an ill-formed one): the token of an operator function is named by it,
   as operator_function_id does, so that a later declaration finds the
   entity held under the operator's name, not under `operator`.  Operators
   that function does not analyse (co_await, a conversion) keep the token */
void semantic_analysis::name_operator_declarator(SyntaxElement d)
{
    SyntaxElement id = DeclaratorParts(d).id;
    if (!id.is(syntax_kind::operator_function_id))
        return;
    name_operator_function(id.operator_function_id());
}

/* the `operator` token of f named by the operator (a declarator's, or a
   template-id's in an expression: [temp.names]/1) */
void semantic_analysis::name_operator_function(OperatorFunctionId f)
{
    if (!f.operator_keyword().is_token() || !f.symbol().is_token())
        return;
    if ((f.size() == 2 || f.size() == 4) &&
        f.symbol().is(standard_keyword::new_, standard_keyword::delete_)) {
        bool is_new = f.symbol().is(standard_keyword::new_);
        bool array = f.is_array_form();
        allocation_function kind = allocation_function::delete_;
        if (is_new && array)
            kind = allocation_function::new_array;
        else if (is_new)
            kind = allocation_function::new_;
        else if (array)
            kind = allocation_function::delete_array;
        tokens.name_token(f.operator_keyword().token(),
                          allocation_function_name(kind));
        return;
    }
    if (f.size() < 2 || f.size() > 3 ||
        tokens[f.symbol().token()].kind != token_kind::operator_or_punctuator)
        return;
    preprocessing_op_or_punc op =
        preprocessing_op_or_punc_primary(tokens[f.symbol().token()].op_or_punc);
    if (f.size() == 3 && op != preprocessing_op_or_punc::LEFT_PARENTHESIS &&
        op != preprocessing_op_or_punc::LEFT_BRACKET)
        return;
    tokens.name_token(f.operator_keyword().token(), operator_name(op));
}

/*
 * The operator-function-id of a declarator: operator @, operator (),
 * operator [], or an allocation or deallocation function's name
 * ([basic.stc.dynamic]/1).  co_await is not analysed.
 */
analysis_result semantic_analysis::operator_function_id(OperatorFunctionId id,
                                                        declarator_meaning &m)
{
    operators_held = true;
    if ((id.size() == 2 || id.size() == 4) &&
        id.symbol().is(standard_keyword::new_, standard_keyword::delete_)) {
        bool is_new = id.symbol().is(standard_keyword::new_);
        bool array = id.is_array_form();
        allocation_function kind = allocation_function::delete_;
        if (is_new && array)
            kind = allocation_function::new_array;
        else if (is_new)
            kind = allocation_function::new_;
        else if (array)
            kind = allocation_function::delete_array;
        /* a declaration of a global one redeclares the implicit
           declaration ([basic.stc.dynamic]/2) */
        implicit_allocation_functions();
        operators_held = false;
        m.has_id = true;
        m.id = id.operator_keyword().token();
        m.operator_function = true;
        m.allocation = kind;
        tokens.name_token(m.id, allocation_function_name(kind));
        return analysis_result::well_formed;
    }
    if (id.size() < 2 || id.size() > 3 || !id.operator_keyword().is_token() ||
        !id.symbol().is_token() ||
        tokens[id.symbol().token()].kind != token_kind::operator_or_punctuator)
        /* co_await */
        return not_supported_because(
            id, "over.oper",
            "an operator function id for co_await or of unrecognized form");
    preprocessing_op_or_punc op = preprocessing_op_or_punc_primary(
        tokens[id.symbol().token()].op_or_punc);
    if (id.size() == 3 && op != preprocessing_op_or_punc::LEFT_PARENTHESIS &&
        op != preprocessing_op_or_punc::LEFT_BRACKET)
        return not_supported_because(
            id, "over.oper",
            "an operator function id with extra tokens after the operator");
    switch (op) {
    case preprocessing_op_or_punc::SPACESHIP:
        if (!tokens.files.behavior.has(
                language_feature::three_way_comparison_operator))
            return not_supported_because(
                id, "over.oper",
                "operator<=> without three-way comparison support");
        break;
    default:
        break;
    }
    operators_held = false;
    m.has_id = true;
    m.id = id.operator_keyword().token();
    m.operator_function = true;
    m.implemented = op;
    tokens.name_token(m.id, operator_name(op));
    return analysis_result::well_formed;
}
namespace
{

/* the operators that have a unary form ([expr.unary.op]/1, [over.oper]/2)
   and those that have only one */
bool has_unary_form(preprocessing_op_or_punc op)
{
    switch (op) {
    case preprocessing_op_or_punc::PLUS:
    case preprocessing_op_or_punc::MINUS:
    case preprocessing_op_or_punc::STAR:
    case preprocessing_op_or_punc::AMPERSAND:
    case preprocessing_op_or_punc::TILDE:
    case preprocessing_op_or_punc::EXCLAMATION:
        return true;
    default:
        return false;
    }
}

bool only_unary(preprocessing_op_or_punc op)
{
    return op == preprocessing_op_or_punc::TILDE ||
           op == preprocessing_op_or_punc::EXCLAMATION;
}
} // namespace

analysis_result semantic_analysis::operator_function_declaration(SyntaxRef n,
                                                                 entity_index f)
{
    if (entity_table[f].details().allocation != allocation_function::none)
        return allocation_function_declaration(n, f);
    const entity &x = entity_table[f];
    preprocessing_op_or_punc op = x.details().implemented;
    const struct type &function = type_table[x.type.unqualified()];
    checked_span<const qualified_type> parameters =
        type_table.parameters(x.type.unqualified());
    bool member = x.enclosing &&
                  entity_table[x.enclosing].kind == entity::Kind::class_type;
    /* [over.oper]/7 (C++23): a member function with an explicit object
       parameter is a non-static member function: its object is the first
       of its parameters, the operands' count then the parameters' */
    const bool nonstatic = x.nonstatic_member || x.explicit_object;
    uint32_t explicit_count = 0;
    if (x.explicit_object)
        explicit_count = 1;
    bool call = op == preprocessing_op_or_punc::LEFT_PARENTHESIS;
    bool subscript = op == preprocessing_op_or_punc::LEFT_BRACKET;
    if (call && member && !nonstatic)
        /* C++23's static operator() (P1169), an extension of clang's
           before: any number of parameters, as a non-static one */
        return analysis_result::well_formed;
    if (subscript && member && !nonstatic)
        /* C++23's static operator[] (P2589) */
        return not_supported_because(n, "over.sub",
                                     "a static operator[] member");
    /* [over.oper]/7: "An operator function shall either be a non-static
       member function or be a non-member function that has at least one
       parameter whose type is a class, a reference to a class, an
       enumeration, or a reference to an enumeration." */
    if (member && !nonstatic)
        return ill_formed(n,
                          "an operator function shall either be a "
                          "non-static member function or be a non-member "
                          "function",
                          "over.oper");
    if (!member) {
        bool of_class = false;
        for (uint32_t i = 0; i < function.parameter_count; i++) {
            qualified_type t = parameters[i];
            const struct type &r = type_table[t.unqualified()];
            if (r.kind == type::Kind::lvalue_reference ||
                r.kind == type::Kind::rvalue_reference)
                t = r.operand;
            type::Kind k = type_table[t.unqualified()].kind;
            if (k == type::Kind::class_type || k == type::Kind::enumeration)
                of_class = true;
        }
        if (!of_class)
            return ill_formed(n,
                              "a non-member operator function shall have at "
                              "least one parameter whose type is a class, a "
                              "reference to a class, an enumeration, or a "
                              "reference to an enumeration",
                              "over.oper");
    }
    /* [over.ass]/1: "A simple assignment operator function shall be a
       non-static member function."  [over.call]/1: "A function call
       operator function is a function named operator() that is a
       non-static member function with an arbitrary number of parameters.
       It may have default arguments."  [over.sub]/1: "A subscripting
       operator function is a function named operator[] that is a
       non-static member function with exactly one parameter." */
    if ((call || subscript || op == preprocessing_op_or_punc::EQUAL) &&
        !nonstatic)
        return ill_formed(n,
                          "a simple assignment, function call or "
                          "subscripting operator function shall be a "
                          "non-static member function",
                          "over.oper");
    if (call)
        return analysis_result::well_formed;
    if (op == preprocessing_op_or_punc::ARROW) {
        /* [over.ref]/1: "A class member access operator function is a
           function named operator-> that is a non-static member function
           taking no parameters." */
        if (!nonstatic || function.parameter_count != explicit_count ||
            function.variadic)
            return ill_formed(n,
                              "a class member access operator function "
                              "shall be a non-static member function taking "
                              "no parameters",
                              "over.ref");
        return analysis_result::well_formed;
    }
    if (subscript &&
        (function.parameter_count != 1 + explicit_count || function.variadic)) {
        if (tokens.files.behavior.has(
                language_feature::multidimensional_subscript))
            /* C++23's operator[] of any number of parameters */
            return not_supported_because(
                n, "over.sub", "an operator[] with other than one parameter");
        return ill_formed(n,
                          "a subscripting operator function shall have "
                          "exactly one parameter",
                          "over.sub");
    }
    /* [over.oper]/10: "An operator function cannot have default arguments
       ([dcl.fct.default]), except where explicitly stated below.  Operator
       functions cannot have more or fewer parameters than the number
       required for the corresponding operator" */
    if (x.details().default_arguments)
        return ill_formed(n,
                          "an operator function cannot have default "
                          "arguments",
                          "over.oper");
    uint32_t operands = function.parameter_count;
    if (member && !x.explicit_object)
        operands++;
    bool count_ok = operands == 2 && !only_unary(op);
    if (operands == 1)
        count_ok = has_unary_form(op) ||
                   op == preprocessing_op_or_punc::PLUS_PLUS ||
                   op == preprocessing_op_or_punc::MINUS_MINUS;
    if (!count_ok || function.variadic)
        return ill_formed(n,
                          "operator functions cannot have more or fewer "
                          "parameters than the number required for the "
                          "corresponding operator",
                          "over.oper");
    if (op == preprocessing_op_or_punc::PLUS_PLUS ||
        op == preprocessing_op_or_punc::MINUS_MINUS) {
        /* [over.inc]/1: "a non-static member function with one parameter
           (which shall be of type int) or a non-member function with two
           parameters (the second of which shall be of type int)" */
        if (operands == 2 &&
            fundamental_of(parameters[function.parameter_count - 1]) !=
                fundamental_type::int_)
            return ill_formed(n,
                              "the parameter of a postfix increment or "
                              "decrement operator function shall be of type "
                              "int",
                              "over.inc");
    }
    return analysis_result::well_formed;
}

/*
 * [class.copy.assign]/1: "A user-declared copy assignment operator
 * X::operator= is a non-static non-template member function of class X
 * with exactly one parameter of type X, X&, const X&, volatile X&, or const
 * volatile X&."
 */
bool semantic_analysis::copy_assignment_operator(entity_index f,
                                                 entity_index c) const
{
    const entity &x = entity_table[f];
    /* (/1: a function template's specialization is none, whatever its
       parameter) */
    if (x.instantiation || !(x.nonstatic_member || x.explicit_object) ||
        x.enclosing != c)
        return false;
    /* an operator+ or operator== of that parameter is none */
    if (!x.operator_function ||
        x.details().implemented != preprocessing_op_or_punc::EQUAL)
        return false;
    const struct type &function = type_table[x.type.unqualified()];
    uint32_t object_parameters = 0;
    if (x.explicit_object)
        object_parameters = 1;
    if (function.parameter_count != 1 + object_parameters || function.variadic)
        return false;
    qualified_type p =
        type_table.parameters(x.type.unqualified())[object_parameters];
    const struct type &r = type_table[p.unqualified()];
    if (r.kind == type::Kind::lvalue_reference)
        p = r.operand;
    const struct type &t = type_table[p.unqualified()];
    return t.kind == type::Kind::class_type && t.entity == c;
}

bool semantic_analysis::moved_bitwise(entity_index c)
{
    /* [class.copy.assign]/9: trivial when no subobject's assignment is an
       operator function and the class has no virtual function */
    const entity &x = entity_table[c];
    return x.defaulted_move_assignment && !x.details().dynamic &&
           !assignment_not_trivial(c);
}

bool semantic_analysis::copied_bitwise(entity_index c)
{
    /* [class.copy.assign]/9: an explicitly defaulted copy assignment
       operator is trivial when the class has no virtual function and no
       subobject's assignment is an operator function; a user-declared move
       assignment operator of the class does not change that (/2 deletes
       only the implicitly declared copy one) */
    const entity &x = entity_table[c];
    return x.defaulted_copy_assignment && !x.details().dynamic &&
           !assignment_not_trivial(c);
}

/* whether class c has a trivial assignment operator that not every use of
   may name: protected, private or deleted */
bool semantic_analysis::restricted_trivial_assignment(entity_index c)
{
    uint32_t name = operator_name(preprocessing_op_or_punc::EQUAL);
    for (entity_index f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        const entity &x = entity_table[f];
        if (x.trivial_assignment && (x.access != Access::public_ || x.deleted))
            return true;
    }
    return false;
}

bool semantic_analysis::assigned_bitwise(entity_index c)
{
    /* [class.copy.assign]/9.1: a class with virtual functions: its
       implicit copy assignment is not trivial (it keeps the virtual table
       pointer): not analysed */
    /* [class.copy.assign]/2: a declared move constructor or move
       assignment operator makes the implicit copy assignment deleted:
       not analysed */
    const entity &x = entity_table[c];
    if (x.details().dynamic ||
        ((x.defaulted_move_constructor || x.defaulted_move_assignment) &&
         !x.defaulted_copy_assignment))
        return false;
    lookup_result found = lookup_qualified(
        c, operator_name(preprocessing_op_or_punc::EQUAL), lookup_filter::any);
    if (found.ambiguous)
        return false;
    /* [class.copy.assign]/1, /3: a copy or move assignment operator is a
       non-template non-static member function; a member template operator=
       or an operator= of another parameter type leaves the implicit one
       trivial */
    if (found.unknown && !(found.unknown_entity &&
                           member_function_template_of(found.unknown_entity)))
        return false;
    for (entity_index overload : overloads_of(found.entity)) {
        if (entity_table[overload].kind != entity::Kind::function)
            return false;
        /* (a base's: its own class's, weighed for the subobject below) */
        if (entity_table[overload].enclosing != c)
            continue;
        if (!entity_table[overload].constraint_unsatisfied &&
            !entity_table[overload].trivial_assignment &&
            (copy_assignment_operator(overload, c) ||
             move_assignment_operator(overload, c)))
            return false;
    }
    owned_array<entity_index> classes;
    subobject_classes(c, classes);
    for (entity_index k : classes)
        if (entity_table[k].kind == entity::Kind::class_type &&
            !assigned_bitwise(k) && !subobject_assigned_by_defaults(k))
            return false;
    return true;
}

/* [class.copy.assign]/9.2: a subobject's class whose copy and move
   assignment operators are both defaulted (and trivial) is assigned by
   them in its owner's implicit operators, whatever other operator= it
   declares (an operator=(X&) is not chosen for const X& or X&&) */
bool semantic_analysis::subobject_assigned_by_defaults(entity_index c)
{
    const entity &x = entity_table[c];
    if (x.kind != entity::Kind::class_type || x.details().dynamic ||
        x.details().virtual_base_count || !x.defaulted_copy_assignment ||
        !x.defaulted_move_assignment)
        return false;
    owned_array<entity_index> classes;
    subobject_classes(c, classes);
    for (entity_index k : classes)
        if (entity_table[k].kind == entity::Kind::class_type &&
            !assigned_bitwise(k) && !subobject_assigned_by_defaults(k))
            return false;
    return true;
}

} // namespace cplusplus
