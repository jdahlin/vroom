/*
 * jump-statement.cpp: [stmt.jump] Jump statements, with [stmt.break],
 * [stmt.cont], [stmt.return] and [stmt.goto].
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 *
 * coroutine-return-statement is coroutine-return-statement.cpp's.
 */
#include "frontend/cplusplus/sema.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{

/*
 * [stmt.jump]/1:
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 */
AnalysisResult SemanticAnalysis::jump_statement(JumpStatement n,
                                                SemanticIndex &built)
{
    if (!n.size() || !first_element(n.elements()).is_token())
        return not_supported_because(n, "stmt.jump",
                                     "a jump statement with no keyword");
    TokenIndex at = first_element(n.elements()).token();
    switch (syntax_parser.keyword_of(tokens[at])) {
    case StandardKeyword::Break:
        /* [stmt.break]/1: "The break statement shall occur only in an
           iteration-statement or a switch statement" */
        if (!function_state.breakable)
            return ill_formed(n,
                              "the break statement shall occur only in an "
                              "iteration-statement or a switch statement",
                              "stmt.break");
        built = statement_node(SemanticNode::Kind::BreakStatement, at);
        return AnalysisResult::WellFormed;
    case StandardKeyword::Continue:
        /* [stmt.cont]/1: "The continue statement shall occur only in an
           iteration-statement" */
        if (!function_state.loops)
            return ill_formed(n,
                              "the continue statement shall occur only in an "
                              "iteration-statement",
                              "stmt.cont");
        built = statement_node(SemanticNode::Kind::ContinueStatement, at);
        return AnalysisResult::WellFormed;
    case StandardKeyword::Goto: {
        if (n.size() != 3 || !first_element(n.elements(1)).is_identifier())
            /* GNU's computed goto */
            return not_supported_because(n, "stmt.goto",
                                         "a goto that is not to an identifier");
        GotoRecord g;
        g.name = label_name(first_element(n.elements(1)).token());
        g.point.scope = current_scope;
        g.point.at = first_element(n.elements()).token();
        g.point.region = function_state.jump_region;
        g.node = n;
        function_state.gotos.append(g);
        const NodeOperands target = {.value = g.name};
        built = statement_node(SemanticNode::Kind::GotoStatement, at, 0, 0, 0,
                               0, &target);
        return AnalysisResult::WellFormed;
    }
    case StandardKeyword::Return: {
        SemanticIndex operand = {};
        AnalysisResult r = return_statement(n, operand);
        built =
            statement_node(SemanticNode::Kind::ReturnStatement, at, operand);
        return r;
    }
    default:
        return not_supported_because(n, "stmt.jump",
                                     "a jump keyword with no rules");
    }
}

/*
 * [stmt.return]/2: "A return statement with no operand shall be used only
 * in a function whose return type is cv void, a constructor, or a
 * destructor.  A return statement with an operand of type void shall be
 * used only in a function whose return type is cv void.  A return statement
 * with any other operand shall be used only in a function whose return type
 * is not cv void; the return statement initializes the glvalue result or
 * prvalue result object of the (explicit or implicit) function call by
 * copy-initialization from the operand."  clang's -Wreturn-mismatch for
 * the first and the last, an error by default.
 */
AnalysisResult SemanticAnalysis::return_statement(SyntaxRef n,
                                                  SemanticIndex &operand_node)
{
    if (function_state.returns_argument_dependent)
        argument_named = true;
    /* [stmt.return.coroutine]/1: "A coroutine shall not enclose a return
       statement" (coroutine_start checks the ones before it) */
    if (function_state.coroutine)
        return ill_formed(n, "a coroutine shall not enclose a return statement",
                          "stmt.return.coroutine");
    function_state.returned = true;
    /* [except.handle]/13: "If a return statement appears in a handler of the function-try-block of a
       constructor, the program is ill-formed" */
    if (function_state.constructor_handler)
        return ill_formed(n,
                          "a return statement shall not appear in a handler "
                          "of the function-try-block of a constructor",
                          "except.handle");
    QualifiedType returns = function_state.returns;
    bool returns_void = fundamental_of(returns) == FundamentalType::Void;
    /* [stmt.if]/2, [dcl.spec.auto]: a discarded return statement neither
       deduces nor, where the type is not deduced yet, is checked against
       it */
    if (function_state.deducing && function_state.discarded) {
        ExpressionMeaning dropped;
        if (n.size() != 3 ||
            first_element(n.elements(1)).is(SyntaxKind::BracedInitList))
            return AnalysisResult::WellFormed;
        return expression(first_element(n.elements(1)), dropped);
    }
    if (function_state.deducing && n.size() == 2) {
        /* [dcl.type.auto.deduct]/2: "If the return statement has no
           operand, then E is void()" */
        VTRY(r, deduce_return(n, none_value, false));
        returns_void = true;
    }
    if (function_state.deducing && n.size() == 3 &&
        first_element(n.elements(1)).is(SyntaxKind::BracedInitList))
        /* [dcl.type.auto.deduct]/3 */
        return ill_formed(n,
                          "if the deduction is for a return statement and E "
                          "is a braced-init-list, the program is ill-formed",
                          "dcl.type.auto.deduct");
    if (n.size() == 2) {
        if (returns_void)
            return AnalysisResult::WellFormed;
        AnalysisResult reported =
            extension_used(DiagnosticId::SemaReturnWithoutValue,
                           first_element(n.elements()).token());
        /* (only an error makes the body invalid, not a downgraded one) */
        if (reported == AnalysisResult::IllFormed && function_state.active &&
            function_state.function)
            entity_table.set(entity_table[function_state.function],
                             &EntityDetails::invalid_body, true);
        return reported;
    }
    if (n.size() != 3)
        return not_supported_because(n, "stmt.return",
                                     "a return statement of unexpected shape");
    SyntaxElement operand = first_element(n.elements(1));
    InitializedValue result;
    if (operand.is(SyntaxKind::BracedInitList)) {
        if (returns_void)
            return ill_formed(n,
                              "a return statement with any other operand "
                              "shall be used only in a function whose return "
                              "type is not cv void",
                              "stmt.return");
        QualifiedType type = returns;
        /* [ext.clang] before C++11 a braced list initializes an aggregate
           or a scalar only */
        if (!tokens.files.behavior.has(LanguageFeature::ListInitialization) &&
            type_table[type.unqualified()].kind == Type::Kind::ClassType &&
            !is_aggregate(class_of(type)))
            return ill_formed(n,
                              "a non-aggregate class cannot be initialized "
                              "with an initializer list",
                              "dcl.init.aggr");
        AnalysisResult r = list_initialization(operand, type, false, result);
        operand_node = result.node;
        return r;
    }
    /* [class.copy.elision]/3: "An implicitly movable entity is a variable
       of automatic storage duration that is either a non-volatile object
       or an rvalue reference to a non-volatile object type."  Returned by
       name it is an xvalue in C++23 and is first tried as an rvalue in
       C++11 to C++20; for a reference result that decides whether the
       initialization is well-formed, which analysis does not follow */
    ExpressionMeaning m;
    bool decltype_auto = false;
    if (function_state.deducing &&
        contains_placeholder(function_state.declared_returns, decltype_auto) &&
        decltype_auto && !operand.is_token() && implicitly_movable(operand))
        /* decltype(auto) of a parenthesized implicitly movable entity: an
           xvalue in C++23 (P2266R3), so decltype((x)) is T&&; an
           unparenthesized name yields its declared type ([dcl.type.decltype]
           /1.3) whatever its category */
        return not_supported_because(
            n, "class.copy.elision",
            "decltype(auto) returning a parenthesized movable entity");
    if (function_state.deducing) {
        AnalysisResult r = expression(operand, m);
        if (r != AnalysisResult::WellFormed)
            return r;
        VTRY_SET(r, deduce_return(n, m, names_entity(operand)));
        returns = function_state.returns;
        returns_void = fundamental_of(returns) == FundamentalType::Void;
    }
    /* [stmt.return]/2: "the destructor for the returned object is
       potentially invoked ([class.dtor], [except.ctor])": a private or
       protected one is named from the function, even when copy elision
       leaves it uncalled */
    if (is_class_type(returns)) {
        const Optional<sema::Class> record = class_or_none(returns);
        if (record && require_complete(returns) &&
            destructor_inaccessible(record.value()))
            return ill_formed(n,
                              "the destructor for the returned object is "
                              "potentially invoked and it is private or "
                              "protected",
                              "stmt.return");
    }
    Type::Kind result_kind = type_table[returns.unqualified()].kind;
    Optional<sema::Variable> movable = implicitly_movable(operand);
    bool reference_result = result_kind == Type::Kind::LvalueReference ||
                            result_kind == Type::Kind::RvalueReference;
    /* a dependent reference type is bound when instantiated, and clang
       accepts an instantiation of a forwarding function (std::move) in the
       old modes that a plain function is refused in: not analysed */
    if (movable && reference_result &&
        (depends_on_template_parameter(returns) ||
         depends_on_template_parameter(entity_table[movable.value()].type)))
        return not_supported_because(
            n, "class.copy.elision",
            "an implicit move into a dependent or instantiated reference");
    /* [over.over]/1: "the return value of a function" */
    AnalysisResult r = AnalysisResult::WellFormed;
    if (!function_state.deducing)
        VTRY_SET(r, target_expression(operand, returns, m));
    const struct Type &object = type_table[m.type.unqualified()];
    /* [ext.clang] before C++11, where an rvalue reference is an extension,
       clang treats a returned name as C++11's [class.copy.elision]/3 does
       when a constructor takes it as an rvalue (a declared move
       constructor): the paths below */
    if (movable && reference_result) {
        /* [class.copy.elision]/3 (C++23, P2266R3): the name of an implicitly
           movable entity is an xvalue, whatever the result's type: a
           reference to it binds as to any xvalue.  Before C++23 it is the
           lvalue it names (the rvalue treatment chooses a constructor, and
           a reference has none).  C++23's feature set is that of
           multidimensional_subscript */
        if (tokens.files.behavior.has(
                LanguageFeature::MultidimensionalSubscript) &&
            m.category == ValueCategory::Lvalue)
            m.category = ValueCategory::Xvalue;
    } else if (movable && m.category == ValueCategory::Lvalue &&
               result_kind == Type::Kind::ClassType &&
               (object.kind == Type::Kind::ClassType ||
                /* [class.copy.elision]/3 (cwg1579): a local of any object
                   type, first tried as an rvalue: int i; return i; for
                   a result constructed from int&& */
                (object.kind == Type::Kind::Fundamental &&
                 tokens.files.behavior.has(
                     LanguageFeature::RvalueReferences))) &&
               (tokens.files.behavior.has(LanguageFeature::RvalueReferences) ||
                /* ([ext.clang] before C++11: where the result's class has a
                   constructor taking an rvalue reference) */
                declares_move_constructor(class_of(returns)) ||
                /* (... or a conversion function with a ref-qualifier) */
                !conversion_ignores_value_category(class_of(object.entity))) &&
               m.type.unqualified() != returns.unqualified()) {
        VTRY_SET(r, move_to_other_class(n, m, returns));
    } else if (movable && m.category == ValueCategory::Lvalue &&
               object.kind == Type::Kind::ClassType &&
               (declares_move_constructor(class_of(object.entity)) ||
                /* ... or, where the copy constructor is deleted, a
                   constructor template may take the rvalue (X(Y<U>&&) with
                   U such that Y<U> is X); the lvalue could only choose the
                   deleted one */
                template_beside_deleted_copy(class_of(object.entity)))) {
        /* the first overload resolution, as an rvalue, finds the move
           constructor viable: it is chosen ([over.ics.rank]/3.2.3), deleted
           or not.  (Another class result is move_to_other_class's; a
           result that is no class, by a conversion function, is not
           analysed) */
        if (m.type.unqualified() == returns.unqualified())
            m.category = ValueCategory::Xvalue;
        else if (!conversion_ignores_value_category(class_of(object.entity)))
            return not_supported_because(
                n, "class.copy.elision",
                "an implicit move that converts to another type");
    } else if (movable && m.category == ValueCategory::Lvalue &&
               object.kind == Type::Kind::ClassType &&
               tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
               m.type.unqualified() == returns.unqualified()) {
        /* [class.copy.elision]/3 (C++20, P1825R0, which clang applies from
           C++11): "overload resolution to select the constructor for the
           copy ... is first performed as if the expression ... were an
           rvalue.  If the first overload resolution fails or was not
           performed, overload resolution is performed again, considering
           the expression ... as an lvalue": a class with no move
           constructor may still take the rvalue another way (X(XRef) by
           an operator XRef()) where X(X &) cannot */
        ExpressionMeaning moved = m;
        moved.category = ValueCategory::Xvalue;
        size_t unsupported_before = unsupported.size();
        AnalysisResult tried = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressed hush(diagnostics);
            tried =
                initialize_with(n, moved, returns, InitForm::Copy).into(result);
        }
        if (tried != AnalysisResult::IllFormed) {
            if (tried == AnalysisResult::Unsupported)
                return not_supported_because(
                    n, "class.copy.elision",
                    "an implicit move whose rvalue overload resolution is "
                    "not analysed");
            operand_node = result.node;
            return tried;
        }
        unsupported.resize(unsupported_before);
    }
    /* a void operand, or (an extension) one in a function returning void,
       is evaluated and discarded */
    operand_node = m.node;
    bool void_operand = m.category == ValueCategory::Prvalue &&
                        fundamental_of(m.type) == FundamentalType::Void;
    if (returns_void) {
        if (void_operand)
            return AnalysisResult::WellFormed;
        return extension_used(DiagnosticId::SemaReturnWithValue,
                              first_element(n.elements()).token());
    }
    if (void_operand)
        return ill_formed(n,
                          "a return statement with an operand of type void "
                          "shall be used only in a function whose return "
                          "type is cv void",
                          "stmt.return");
    r = initialize_with(n, m, returns, InitForm::Copy).into(result);
    operand_node = result.node;
    return r;
}

bool SemanticAnalysis::template_beside_deleted_copy(sema::Class c) const
{
    const Entity &x = entity_table[c];
    if ((!x.details().constructor_template &&
         !x.details().constructor_templates) ||
        !tokens.files.behavior.has(LanguageFeature::RvalueReferences))
        return false;
    OwnedArray<sema::Function> copies;
    special_members(c, ImplicitMember::CopyConstructor, copies);
    bool deleted = false;
    for (sema::Function k : copies)
        deleted |= entity_table[k].deleted;
    return deleted;
}

/*
 * [class.copy.elision]/3: "overload resolution to select the constructor
 * for the copy ... is first performed as if the expression or operand were
 * an rvalue.  If the first overload resolution fails or was not performed,
 * overload resolution is performed again, considering the expression or
 * operand as an lvalue."  For a returned entity of another class than the
 * result's, in every mode before C++23 as clang applies it ([impl.clang]
 * P1825R0 as a defect report): m becomes an xvalue where the conversion
 * from the rvalue exists, a deleted or ambiguous one included.  C++23's
 * operand is an xvalue and has no second resolution (P2266R3).
 */
AnalysisResult SemanticAnalysis::move_to_other_class(SyntaxRef n,
                                                     ExpressionMeaning &m,
                                                     QualifiedType returns)
{
    ExpressionMeaning rvalue = m;
    rvalue.category = ValueCategory::Xvalue;
    if (!tokens.files.behavior.has(
            LanguageFeature::MultidimensionalSubscript)) {
        ConversionSequence first =
            implicit_conversion_sequence(rvalue, returns, true);
        if (first.kind == ConversionSequence::Form::Bad)
            return AnalysisResult::WellFormed;
        if (first.kind == ConversionSequence::Form::Unknown)
            return not_supported_because(
                n, "class.copy.elision",
                "an implicit move whose first overload resolution is unknown");
        /* [impl.clang] an int returned as R(int&&) and R(int&&, int = 0)
           is ambiguous as an rvalue: the second resolution as an lvalue
           stands */
        if (first.ambiguous &&
            type_table[m.type.unqualified()].kind == Type::Kind::Fundamental)
            return AnalysisResult::WellFormed;
    }
    /* [impl.clang] before C++11 the rvalue's choice stands where it takes
       an rvalue reference, or is a conversion function with a
       ref-qualifier (VerifyInitializationSequenceCXX98); a copy by const
       reference does not displace a constructor that takes the entity as
       a non-const lvalue */
    if (!tokens.files.behavior.has(LanguageFeature::RvalueReferences)) {
        ConversionSequence first =
            implicit_conversion_sequence(rvalue, returns, true);
        const Optional<sema::Function> f = function_or_none(first.function);
        if (first.kind == ConversionSequence::Form::UserDefined && f &&
            f.value().entity().conversion_function) {
            if (f.value().entity().member_ref != RefQualifier::None)
                m = rvalue;
            return AnalysisResult::WellFormed;
        }
        if (takes_only_lvalue_of(returns, m.type))
            return AnalysisResult::WellFormed;
    }
    m = rvalue;
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::base_class_of(QualifiedType base, QualifiedType derived)
{
    const struct Type &b = type_table[base.unqualified()];
    const struct Type &d = type_table[derived.unqualified()];
    return b.kind == Type::Kind::ClassType && d.kind == Type::Kind::ClassType &&
           derived_from(class_of(derived), class_of(base));
}

bool SemanticAnalysis::takes_only_lvalue_of(QualifiedType result,
                                            QualifiedType from)
{
    bool lvalue = false;
    for (sema::Function k : constructors_of(class_of(result))) {
        const sema::FunctionType f = signature(k);
        if (!f.parameter_count())
            continue;
        QualifiedType first = signature(k).parameters()[0];
        const struct Type &p = type_table[first.unqualified()];
        if (p.kind == Type::Kind::RvalueReference &&
            (p.operand.unqualified() == from.unqualified() ||
             base_class_of(p.operand, from)))
            return false;
        if (p.kind == Type::Kind::LvalueReference &&
            p.operand.unqualified() == from.unqualified() &&
            !p.operand.cv().has(cv_const))
            lvalue = true;
    }
    return lvalue;
}

/*
 * [class.copy.elision]/3: "An implicitly movable entity is a variable of
 * automatic storage duration that is either a non-volatile object or an
 * rvalue reference to a non-volatile object type."  The entity an operand
 * names by an id-expression (in parentheses or not), or none.
 */
Optional<sema::Variable>
SemanticAnalysis::implicitly_movable(SyntaxElement operand)
{
    SyntaxElement named = operand;
    while (!named.is_token() && named.is(SyntaxKind::PrimaryExpression) &&
           named.size() == 3)
        named = first_element(named.elements(1));
    if (!named.is_token() ||
        tokens[named.token()].kind != TokenKind::Identifier)
        return {};
    const Optional<sema::Declared> e =
        declared_or_none(lookup(tokens.identifier(named.token())));
    if (!e || !e.value().entity().automatic)
        return {};
    /* [class.copy.elision]/3: the variable must be declared in the
       innermost function or lambda. A captured local belongs to the
       enclosing function. */
    sema::Scope owner = scope_at(e.value().entity().enclosing);
    while (!owner.is_global() &&
           entity_table[owner].kind != Entity::Kind::Function)
        owner = entity_table[owner].enclosing;
    if (owner != index_of(function_state.function))
        return {};
    QualifiedType t = e.value().entity().type;
    const struct Type &k = type_table[t.unqualified()];
    if (k.kind == Type::Kind::LvalueReference)
        return {};
    if (k.kind == Type::Kind::RvalueReference)
        t = k.operand;
    if (t.cv().has(cv_volatile))
        return {};
    return variable_or_none(index_of(e));
}

} // namespace cplusplus
