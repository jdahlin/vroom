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

uint32_t SemanticAnalysis::operator_name(PreprocessingOpOrPunc op)
{
    auto at = static_cast<size_t>(op);
    while (operator_names.size() <= at)
        operator_names.append(0);
    if (operator_names[at])
        return operator_names[at];
    const char *rest = preprocessing_op_or_punc_spelling(op);
    if (op == PreprocessingOpOrPunc::LeftParenthesis)
        rest = "()";
    else if (op == PreprocessingOpOrPunc::LeftBracket)
        rest = "[]";
    operator_names[at] = operator_identifier(rest, strlen(rest));
    return operator_names[at];
}

uint32_t SemanticAnalysis::operator_identifier(const char *rest,
                                               size_t length) const
{
    /* the spelling operator@, which no identifier has */
    OwnedBuffer spelling;
    common::buffer_string_append(spelling.get(), "operator");
    common::buffer_append(spelling.get(), rest, length);
    return tokens.pp.identifier(spelling.data(), spelling.size()) + 1;
}

uint32_t
SemanticAnalysis::allocation_function_name(AllocationFunction kind) const
{
    const char *rest = " new";
    switch (kind) {
    case AllocationFunction::NewArray:
        rest = " new[]";
        break;
    case AllocationFunction::Delete:
        rest = " delete";
        break;
    case AllocationFunction::DeleteArray:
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
void SemanticAnalysis::name_operator_declarator(SyntaxElement d)
{
    SyntaxElement id = DeclaratorParts(d).id;
    if (!id.is(SyntaxKind::OperatorFunctionId))
        return;
    name_operator_function(id.operator_function_id());
}

/* the `operator` token of f named by the operator (a declarator's, or a
   template-id's in an expression: [temp.names]/1) */
void SemanticAnalysis::name_operator_function(OperatorFunctionId f)
{
    if (!f.operator_keyword().is_token() || !f.symbol().is_token())
        return;
    if ((f.size() == 2 || f.size() == 4) &&
        f.symbol().is(StandardKeyword::New, StandardKeyword::Delete)) {
        bool is_new = f.symbol().is(StandardKeyword::New);
        bool array = f.is_array_form();
        AllocationFunction kind = AllocationFunction::Delete;
        if (is_new && array)
            kind = AllocationFunction::NewArray;
        else if (is_new)
            kind = AllocationFunction::New;
        else if (array)
            kind = AllocationFunction::DeleteArray;
        tokens.name_token(f.operator_keyword().token(),
                          allocation_function_name(kind));
        return;
    }
    if (f.size() < 2 || f.size() > 3 ||
        tokens[f.symbol().token()].kind != TokenKind::OperatorOrPunctuator)
        return;
    PreprocessingOpOrPunc op =
        preprocessing_op_or_punc_primary(tokens[f.symbol().token()].op_or_punc);
    if (f.size() == 3 && op != PreprocessingOpOrPunc::LeftParenthesis &&
        op != PreprocessingOpOrPunc::LeftBracket)
        return;
    tokens.name_token(f.operator_keyword().token(), operator_name(op));
}

/*
 * The operator-function-id of a declarator: operator @, operator (),
 * operator [], or an allocation or deallocation function's name
 * ([basic.stc.dynamic]/1).  co_await is not analysed.
 */
AnalysisResult SemanticAnalysis::operator_function_id(OperatorFunctionId id,
                                                      DeclaratorMeaning &m)
{
    operators_held = true;
    if ((id.size() == 2 || id.size() == 4) &&
        id.symbol().is(StandardKeyword::New, StandardKeyword::Delete)) {
        bool is_new = id.symbol().is(StandardKeyword::New);
        bool array = id.is_array_form();
        AllocationFunction kind = AllocationFunction::Delete;
        if (is_new && array)
            kind = AllocationFunction::NewArray;
        else if (is_new)
            kind = AllocationFunction::New;
        else if (array)
            kind = AllocationFunction::DeleteArray;
        /* a declaration of a global one redeclares the implicit
           declaration ([basic.stc.dynamic]/2) */
        implicit_allocation_functions();
        implicit_aligned_allocation_functions();
        operators_held = false;
        m.has_id = true;
        m.id = id.operator_keyword().token();
        m.operator_function = true;
        m.allocation = kind;
        tokens.name_token(m.id, allocation_function_name(kind));
        return AnalysisResult::WellFormed;
    }
    if (id.size() < 2 || id.size() > 3 || !id.operator_keyword().is_token() ||
        !id.symbol().is_token() ||
        tokens[id.symbol().token()].kind != TokenKind::OperatorOrPunctuator) {
        /* co_await */
        operators_held_any = true;
        return not_supported_because(
            id, "over.oper",
            "an operator function id for co_await or of unrecognized form");
    }
    PreprocessingOpOrPunc op = preprocessing_op_or_punc_primary(
        tokens[id.symbol().token()].op_or_punc);
    if (id.size() == 3 && op != PreprocessingOpOrPunc::LeftParenthesis &&
        op != PreprocessingOpOrPunc::LeftBracket) {
        operators_held_any = true;
        return not_supported_because(
            id, "over.oper",
            "an operator function id with extra tokens after the operator");
    }
    switch (op) {
    case PreprocessingOpOrPunc::Spaceship:
        if (!tokens.files.behavior.has(
                LanguageFeature::ThreeWayComparisonOperator)) {
            operators_held_symbols.append(op);
            return not_supported_because(
                id, "over.oper",
                "operator<=> without three-way comparison support");
        }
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
    return AnalysisResult::WellFormed;
}

/* [over.match.oper]/3: a declaration not analysed that spells operator op
   (or, for a comparison, operator== or operator<=>, whose rewritten
   candidates it may have: /3.4) */
bool SemanticAnalysis::operator_may_be_held(PreprocessingOpOrPunc op) const
{
    if (operators_held_any)
        return true;
    bool comparison = op == PreprocessingOpOrPunc::EqualEqual ||
                      op == PreprocessingOpOrPunc::ExclamationEqual ||
                      op == PreprocessingOpOrPunc::Less ||
                      op == PreprocessingOpOrPunc::Greater ||
                      op == PreprocessingOpOrPunc::LessEqual ||
                      op == PreprocessingOpOrPunc::GreaterEqual ||
                      op == PreprocessingOpOrPunc::Spaceship;
    bool held = false;
    for (PreprocessingOpOrPunc h : operators_held_symbols)
        if (h == op || (comparison && (h == PreprocessingOpOrPunc::EqualEqual ||
                                       h == PreprocessingOpOrPunc::Spaceship)))
            held = true;
    return held;
}
namespace
{

/* the operators that have a unary form ([expr.unary.op]/1, [over.oper]/2)
   and those that have only one */
bool has_unary_form(PreprocessingOpOrPunc op)
{
    switch (op) {
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
    case PreprocessingOpOrPunc::Star:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::Tilde:
    case PreprocessingOpOrPunc::Exclamation:
        return true;
    default:
        return false;
    }
}

bool only_unary(PreprocessingOpOrPunc op)
{
    return op == PreprocessingOpOrPunc::Tilde ||
           op == PreprocessingOpOrPunc::Exclamation;
}
} // namespace

AnalysisResult SemanticAnalysis::operator_function_declaration(SyntaxRef n,
                                                               EntityIndex f)
{
    if (entity_table[f].details().allocation != AllocationFunction::None) {
        const uint32_t before = allocation_declarations_analysed;
        const AnalysisResult declared = allocation_function_declaration(n, f);
        /* (an ill-formed one is analysed too: none a new may choose; so
           is one whose error was recovered, invalid_allocation) */
        if ((declared == AnalysisResult::IllFormed ||
             entity_table[f].invalid_allocation) &&
            allocation_declarations_analysed == before)
            allocation_declarations_analysed++;
        return declared;
    }
    const Entity &x = entity_table[f];
    PreprocessingOpOrPunc op = x.details().implemented;
    const struct Type &function = type_table[x.type.unqualified()];
    CheckedSpan<const QualifiedType> parameters =
        type_table.parameters(x.type.unqualified());
    bool member = x.enclosing &&
                  entity_table[x.enclosing].kind == Entity::Kind::ClassType;
    /* [over.oper]/7 (C++23): a member function with an explicit object
       parameter is a non-static member function: its object is the first
       of its parameters, the operands' count then the parameters' */
    const bool nonstatic = x.nonstatic_member || x.explicit_object;
    uint32_t explicit_count = 0;
    if (x.explicit_object)
        explicit_count = 1;
    bool call = op == PreprocessingOpOrPunc::LeftParenthesis;
    bool subscript = op == PreprocessingOpOrPunc::LeftBracket;
    if (call && member && !nonstatic)
        /* C++23's static operator() (P1169), an extension of clang's
           before: any number of parameters, as a non-static one */
        return AnalysisResult::WellFormed;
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
            QualifiedType t = parameters[i];
            const struct Type &r = type_table[t.unqualified()];
            if (r.kind == Type::Kind::LvalueReference ||
                r.kind == Type::Kind::RvalueReference)
                t = r.operand;
            Type::Kind k = type_table[t.unqualified()].kind;
            if (k == Type::Kind::ClassType || k == Type::Kind::Enumeration)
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
    if ((call || subscript || op == PreprocessingOpOrPunc::Equal) && !nonstatic)
        return ill_formed(n,
                          "a simple assignment, function call or "
                          "subscripting operator function shall be a "
                          "non-static member function",
                          "over.oper");
    if (call)
        return AnalysisResult::WellFormed;
    if (op == PreprocessingOpOrPunc::Arrow) {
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
        return AnalysisResult::WellFormed;
    }
    if (subscript &&
        (function.parameter_count != 1 + explicit_count || function.variadic)) {
        if (tokens.files.behavior.has(
                LanguageFeature::MultidimensionalSubscript))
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
                   op == PreprocessingOpOrPunc::PlusPlus ||
                   op == PreprocessingOpOrPunc::MinusMinus;
    if (!count_ok || function.variadic)
        return ill_formed(n,
                          "operator functions cannot have more or fewer "
                          "parameters than the number required for the "
                          "corresponding operator",
                          "over.oper");
    if (op == PreprocessingOpOrPunc::PlusPlus ||
        op == PreprocessingOpOrPunc::MinusMinus) {
        /* [over.inc]/1: "a non-static member function with one parameter
           (which shall be of type int) or a non-member function with two
           parameters (the second of which shall be of type int)" */
        if (operands == 2 &&
            fundamental_of(parameters[function.parameter_count - 1]) !=
                FundamentalType::Int)
            return ill_formed(n,
                              "the parameter of a postfix increment or "
                              "decrement operator function shall be of type "
                              "int",
                              "over.inc");
    }
    return AnalysisResult::WellFormed;
}

/*
 * [class.copy.assign]/1: "A user-declared copy assignment operator
 * X::operator= is a non-static non-template member function of class X
 * with exactly one parameter of type X, X&, const X&, volatile X&, or const
 * volatile X&."
 */
bool SemanticAnalysis::copy_assignment_operator(EntityIndex f,
                                                EntityIndex c) const
{
    const Entity &x = entity_table[f];
    /* (/1: a function template's specialization is none, whatever its
       parameter) */
    if (x.instantiation || !(x.nonstatic_member || x.explicit_object) ||
        x.enclosing != c)
        return false;
    /* an operator+ or operator== of that parameter is none */
    if (!x.operator_function ||
        x.details().implemented != PreprocessingOpOrPunc::Equal)
        return false;
    const struct Type &function = type_table[x.type.unqualified()];
    uint32_t object_parameters = 0;
    if (x.explicit_object)
        object_parameters = 1;
    if (function.parameter_count != 1 + object_parameters || function.variadic)
        return false;
    QualifiedType p =
        type_table.parameters(x.type.unqualified())[object_parameters];
    const struct Type &r = type_table[p.unqualified()];
    if (r.kind == Type::Kind::LvalueReference)
        p = r.operand;
    const struct Type &t = type_table[p.unqualified()];
    return t.kind == Type::Kind::ClassType && t.entity == c;
}

bool SemanticAnalysis::moved_bitwise(EntityIndex c)
{
    /* [class.copy.assign]/9: trivial when no subobject's assignment is an
       operator function and the class has no virtual function */
    const Entity &x = entity_table[c];
    return x.defaulted_move_assignment && !x.details().dynamic &&
           !assignment_not_trivial(c);
}

bool SemanticAnalysis::copied_bitwise(EntityIndex c)
{
    /* [class.copy.assign]/9: an explicitly defaulted copy assignment
       operator is trivial when the class has no virtual function and no
       subobject's assignment is an operator function; a user-declared move
       assignment operator of the class does not change that (/2 deletes
       only the implicitly declared copy one) */
    const Entity &x = entity_table[c];
    return x.defaulted_copy_assignment && !x.details().dynamic &&
           !assignment_not_trivial(c);
}

/* whether class c has a trivial assignment operator that not every use of
   may name: protected, private or deleted */
bool SemanticAnalysis::restricted_trivial_assignment(EntityIndex c)
{
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        const Entity &x = entity_table[f];
        if (x.trivial_assignment && (x.access != Access::Public || x.deleted))
            return true;
    }
    return false;
}

/*
 * [class.copy.assign]/2: class c's copy assignment operator takes X& (a
 * const source does not bind): defaulted or declared so, or implicit with a
 * subobject whose operator is.  A trivial one is no entity, so its owner's
 * form is found through the subobjects.
 */
bool SemanticAnalysis::copy_assignment_needs_non_const(EntityIndex c)
{
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType)
        return false;
    if (x.defaulted_copy_assignment)
        return x.defaulted_copy_assignment_non_const;
    bool declared = false;
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        if (entity_table[f].constraint_unsatisfied ||
            !copy_assignment_operator(f, c))
            continue;
        QualifiedType p =
            type_table.parameters(entity_table[f].type.unqualified())[0];
        const struct Type &r = type_table[p.unqualified()];
        if (r.kind != Type::Kind::LvalueReference ||
            r.operand.cv().has(cv_const))
            return false;
        declared = true;
    }
    if (declared)
        return true;
    /* a defined class's subobjects are fixed: the answer from them is too */
    size_t at = c.index();
    if (x.defined && at < copy_assignment_subobjects_memo.size() &&
        copy_assignment_subobjects_memo[at] != 0)
        return copy_assignment_subobjects_memo[at] == 2;
    bool needs = false;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (copy_assignment_needs_non_const(k)) {
            needs = true;
            break;
        }
    if (x.defined) {
        if (at >= copy_assignment_subobjects_memo.size()) {
            size_t old = copy_assignment_subobjects_memo.size();
            copy_assignment_subobjects_memo.resize(at + 1);
            for (size_t i = old; i <= at; i++)
                copy_assignment_subobjects_memo[i] = 0;
        }
        copy_assignment_subobjects_memo[at] = 1;
        if (needs)
            copy_assignment_subobjects_memo[at] = 2;
    }
    return needs;
}

/*
 * [class.copy.assign]/3, /7: a non-const rvalue of class c is assigned: by a
 * move assignment operator, an implicit one that is not deleted (each
 * subobject's rvalue is assigned), or a copy one taking const X&.
 */
bool SemanticAnalysis::rvalue_assignment_binds(EntityIndex c)
{
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType || x.defaulted_move_assignment ||
        !copy_assignment_needs_non_const(c))
        return true;
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload)
        if (!entity_table[f].implicit && !entity_table[f].deleted &&
            move_assignment_operator(f, c))
            return true;
    /* /3: no implicit move assignment operator beside these */
    if (x.defaulted_copy_assignment || x.details().user_copy_assignments ||
        x.defaulted_copy_constructor || x.defaulted_nonconst_copy_constructor ||
        declares_copy_constructor(c) || x.defaulted_move_constructor ||
        user_declares_move_constructor(c) ||
        (x.details().destructor &&
         !entity_table[x.details().destructor].implicit))
        return false;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (!rvalue_assignment_binds(k))
            return false;
    return true;
}

/* [dcl.init.ref]/5: whether class c's copy or move assignment operator
   binds the right operand, of type c */
bool SemanticAnalysis::assignment_source_binds(EntityIndex c,
                                               const ExpressionMeaning &right)
{
    if (right.type.cv().has(cv_const))
        return !copy_assignment_needs_non_const(c);
    return right.category == ValueCategory::Lvalue ||
           rvalue_assignment_binds(c);
}

bool SemanticAnalysis::assigned_bitwise(EntityIndex c)
{
    /* a defined class's answer is fixed: a chain of N bases looked up
       operator= through the whole chain at each level (N^3) */
    size_t at = c.index();
    if (entity_table[c].defined && at < assigned_bitwise_memo.size() &&
        assigned_bitwise_memo[at] != 0)
        return assigned_bitwise_memo[at] == 2;
    bool bitwise = assigned_bitwise_unmemoized(c);
    if (entity_table[c].defined) {
        if (at >= assigned_bitwise_memo.size()) {
            size_t old = assigned_bitwise_memo.size();
            assigned_bitwise_memo.resize(at + 1);
            for (size_t i = old; i <= at; i++)
                assigned_bitwise_memo[i] = 0;
        }
        assigned_bitwise_memo[at] = 1;
        if (bitwise)
            assigned_bitwise_memo[at] = 2;
    }
    return bitwise;
}

bool SemanticAnalysis::assigned_bitwise_unmemoized(EntityIndex c)
{
    /* [class.copy.assign]/9.1: a class with virtual functions: its
       implicit copy assignment is not trivial (it keeps the virtual table
       pointer): not analysed */
    /* [class.copy.assign]/2: a declared move constructor or move
       assignment operator makes the implicit copy assignment deleted:
       not analysed */
    const Entity &x = entity_table[c];
    if (x.details().dynamic ||
        ((x.defaulted_move_constructor || x.defaulted_move_assignment) &&
         !x.defaulted_copy_assignment))
        return false;
    LookupResult found = lookup_qualified(
        c, operator_name(PreprocessingOpOrPunc::Equal), LookupFilter::Any);
    if (found.ambiguous)
        return false;
    /* [class.copy.assign]/1, /3: a copy or move assignment operator is a
       non-template non-static member function; a member template operator=
       or an operator= of another parameter type leaves the implicit one
       trivial */
    if (found.unknown && !(found.unknown_entity &&
                           member_function_template_of(found.unknown_entity)))
        return false;
    for (EntityIndex overload : overloads_of(found.entity)) {
        if (entity_table[overload].kind != Entity::Kind::Function)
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
    return !assignment_not_trivial(c);
}

/* [class.copy.assign]/9, /12: a non-const lvalue of class c, as an X&
   operator= assigns its subobjects, chooses a user-provided
   operator=(C&), c's or a subobject's, over a defaulted const C& one */
bool SemanticAnalysis::non_const_source_calls_function(EntityIndex c)
{
    if (entity_table[c].kind != Entity::Kind::ClassType)
        return false;
    uint32_t name = operator_name(PreprocessingOpOrPunc::Equal);
    for (EntityIndex f = entity_table.find(c, name);
         f && entity_table[f].enclosing == c;
         f = entity_table[f].details().next_overload) {
        const Entity &x = entity_table[f];
        if (x.implicit || x.trivial_assignment || x.constraint_unsatisfied ||
            !copy_assignment_operator(f, c))
            continue;
        QualifiedType p = type_table.parameters(x.type.unqualified())[0];
        const struct Type &r = type_table[p.unqualified()];
        if (r.kind == Type::Kind::LvalueReference &&
            !r.operand.cv().has(cv_const))
            return true;
    }
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    /* (a subobject whose own copy takes const X& passes it a const source) */
    for (EntityIndex k : classes)
        if (copy_assignment_needs_non_const(k) &&
            non_const_source_calls_function(k))
            return true;
    return false;
}

/* [class.copy.assign]/9.2: a subobject's class whose copy and move
   assignment operators are both defaulted (and trivial) is assigned by
   them in its owner's implicit operators, whatever other operator= it
   declares (an operator=(X&) is not chosen for const X& or X&&) */
bool SemanticAnalysis::subobject_assigned_by_defaults(EntityIndex c)
{
    const Entity &x = entity_table[c];
    if (x.kind != Entity::Kind::ClassType || x.details().dynamic ||
        x.details().virtual_base_count || !x.defaulted_copy_assignment ||
        !x.defaulted_move_assignment)
        return false;
    OwnedArray<EntityIndex> classes;
    subobject_classes(c, classes);
    for (EntityIndex k : classes)
        if (entity_table[k].kind == Entity::Kind::ClassType &&
            !assigned_bitwise(k) && !subobject_assigned_by_defaults(k))
            return false;
    return true;
}

} // namespace cplusplus
