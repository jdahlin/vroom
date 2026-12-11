/*
 * try-block.cpp: [except.pre] Exception handling: the try-block and its
 * handlers.
 *
 *     try-block:
 *         try compound-statement handler-seq
 *
 *     function-try-block:
 *         try ctor-initializer_opt compound-statement handler-seq
 *
 *     handler-seq:
 *         handler handler-seq_opt
 *
 *     handler:
 *         catch ( exception-declaration ) compound-statement
 *
 *     exception-declaration:
 *         attribute-specifier-seq_opt type-specifier-seq declarator
 *         attribute-specifier-seq_opt type-specifier-seq abstract-declarator_opt
 *         ...
 *
 * [stmt.pre]/1 makes the try-block a statement; the function-try-block is
 * a function-body's (function-definition.cpp).  [basic.scope.block]/1:
 * "Each ... handler ... introduces a block scope that includes that
 * statement or handler", so the exception-declaration's name is declared
 * in a scope around the handler's compound-statement.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/syntax-parts.h"

namespace cplusplus
{

/*
 * [except.pre]/1: "The optional attribute-specifier-seq in an
 * exception-declaration appertains to the formal parameter of the
 * handler."  The try-block's compound-statement and each handler are
 * block scopes ([basic.scope.block]/1).
 */
/*
 * [stmt.dcl]/3, [except.handle]/2: whether n has a label a jump from outside
 * the try-block could target: an identifier label, or a case or default
 * whose switch is not within it (switched)
 */
bool SemanticAnalysis::entry_label(SyntaxElement n, bool switched) const
{
    if (n.is_token())
        return false;
    if (n.is(SyntaxKind::LabeledStatement)) {
        uint32_t i = 0;
        OwnedArray<SyntaxElement> leading;
        listed_elements(n, leading);
        while (i < leading.size() && !leading[i].is_token())
            i++;
        /* (an identifier label: a goto into the try-block is the function
           definition's check, [except.handle]/2) */
        if (i < leading.size() &&
            tokens[leading[i].token()].kind == TokenKind::Keyword && !switched)
            return true;
    }
    if (n.size() && first_element(n.elements()).is_token() &&
        tokens[first_element(n.elements()).token()].kind ==
            TokenKind::Keyword &&
        syntax_parser.keyword_of(tokens[first_element(n.elements()).token()]) ==
            StandardKeyword::Switch)
        switched = true;
    for (auto c : n.elements())
        if (entry_label(c, switched))
            return true;
    return false;
}

Built SemanticAnalysis::try_block(TryBlock n)
{
    SemanticIndex built;
    if (entry_label(n, false))
        return {
            not_supported_because(n, "except.handle", "a labeled try block"),
            built};
    /* try compound-statement handler-seq (one handler alone is a child) */
    if (n.size() < 3 ||
        !first_element(n.elements(1)).is(SyntaxKind::CompoundStatement))
        return {not_supported_because(n, "except.pre",
                                      "a try block of unexpected shape"),
                built};
    SemanticIndex body = {};
    AnalysisResult result;
    {
        ScopedValue<size_t> inside(try_entities, entity_table.size());
        jump_region_parents.append(function_state.jump_region);
        ScopedValue<uint32_t> region(function_state.jump_region,
                                     jump_region_parents.size());
        result = statement(first_element(n.elements(1))).into(body);
    }
    SemanticIndex handled = {};
    OwnedArray<SyntaxElement> parts;
    for (SyntaxElement part : n.elements(2))
        parts.append(part);
    result =
        worse(result, handlers(n, {parts.data(), parts.size()}).into(handled));
    handled = semantics.with(handled, [&](SemanticNode &changed) {
        changed.edit<node::TryStatement>().set_block(body);
    });
    built = handled;
    return {result, built};
}

/* [except.pre]/1: function-try-block: try ctor-initializer_opt compound-statement handler-seq: the
   handlers of a function_body's d, in the scope of the parameters ([except.handle]/11) */
Built SemanticAnalysis::function_handlers(SyntaxElement handler_seq)
{
    SemanticIndex built;
    SyntaxElement parts[1] = {handler_seq};
    return {handlers(handler_seq, {parts, 1}, current_scope).into(built),
            built};
}

/* a try_statement (its a 0) of the handlers in parts, a handler-seq or a handler each */
Built SemanticAnalysis::handlers(SyntaxElement n,
                                 CheckedSpan<const SyntaxElement> parts,
                                 EntityIndex conflicts)
{
    SemanticIndex built;
    AnalysisResult result = AnalysisResult::WellFormed;
    OwnedArray<SemanticIndex> handled;
    OwnedArray<SyntaxElement> items;
    for (SyntaxElement part : parts) {
        if (part.is(SyntaxKind::HandlerSeq)) {
            for (auto h : part.elements())
                items.append(h);
        } else {
            items.append(part);
        }
    }
    for (size_t i = 0; i < items.size(); i++) {
        if (!items[i].is(SyntaxKind::Handler))
            return {
                worse(result, not_supported_because(
                                  n, "except.pre",
                                  "something other than a handler after try")),
                built};
        SemanticIndex one = {};
        /* [except.handle]/5: "A handler for a ... catch (...) ... shall be the last handler" */
        jump_region_parents.append(function_state.jump_region);
        ScopedValue<uint32_t> region(function_state.jump_region,
                                     jump_region_parents.size());
        ScopedValue<uint32_t> in_handler(function_state.jump_handler,
                                         function_state.jump_region);
        result = worse(result, handler(Handler(items[i]), conflicts).into(one));
        handled.append(one);
    }
    built = make<node::TryStatement>(first_token(n), {.handlers = handled});
    return {result, built};
}

/*
 * [except.handle]/1: "The exception-declaration shall not denote an
 * incomplete type, an abstract class type, or an rvalue reference type";
 * "A handler of type 'array of T' or function type T is adjusted to be of
 * type 'pointer to T'" (/3 matches by the type without references and
 * top-level cv).  /10: "the variable declared by the exception-declaration,
 * of type cv T or cv T&, is initialized from the exception object, of type
 * E, as follows" (copy-initialization from an lvalue of the object's type).
 */
Built SemanticAnalysis::handler(Handler n, EntityIndex conflicts)
{
    SemanticIndex built;
    if (n.size() != 5 ||
        !first_element(n.elements(2)).is(SyntaxKind::ExceptionDeclaration) ||
        !last_element(n.elements()).is(SyntaxKind::CompoundStatement))
        return {not_supported_because(n, "except.pre",
                                      "a handler of unexpected shape"),
                built};
    SyntaxElement declaration = first_element(n.elements(2));
    ScopedValue in_handler(current_scope);
    open_scope(conflicts, false);
    AnalysisResult result = AnalysisResult::WellFormed;
    EntityIndex variable = 0;
    SemanticIndex declared = {};
    QualifiedType caught;
    bool catch_all = declaration.size() == 1 &&
                     first_element(declaration.elements()).is_token();
    if (!catch_all) {
        uint32_t spec = 0, name = 0;
        OwnedArray<SyntaxElement> part;
        listed_elements(declaration, part);
        for (uint32_t i = 0; i < declaration.size(); i++) {
            if (part[i].is(SyntaxKind::DeclSpecifierSeq,
                           SyntaxKind::TypeSpecifierSeq))
                spec = i + 1;
            else if (spec && !name)
                name = i + 1;
        }
        if (!spec)
            return {not_supported_because(
                        n, "except.pre",
                        "an exception-declaration with no type specifiers"),
                    built};
        Specified s;
        result = decl_specifier_seq(part[spec - 1], s, false);
        if (result == AnalysisResult::WellFormed && name) {
            size_t first = block_variables.size();
            ScopedValue claimable(declarations_claimable, false);
            DeclaratorMeaning probe;
            QualifiedType t = s.type;
            {
                /* ([impl.clang] a run-time bound is analysed, then refused) */
                ScopedValue<bool> run_time(variable_length_declarator, true);
                result = declarator(declaration, part[name - 1], t, probe);
            }
            if (result == AnalysisResult::WellFormed && has_variable_bound(t))
                return {ill_formed(declaration,
                                   "a handler cannot catch a variably modified "
                                   "type",
                                   "ext.clang"),
                        built};
            if (result == AnalysisResult::WellFormed && probe.has_id) {
                /* [except.handle]/10: initialized from an lvalue of the exception object's type */
                caught = decayed(t);
                ExpressionMeaning m;
                m.type = QualifiedType::make(caught.unqualified(), cv_none);
                m.category = ValueCategory::Lvalue;
                m.evaluation = Constness::NotConstant;
                m.node = make<node::ExceptionObject>(m, n.first_token());
                result =
                    declare_with_initializer(declaration, part[name - 1],
                                             part[name - 1], true, s, false, m);
                if (result == AnalysisResult::WellFormed) {
                    variable = last_declared;
                    declared = declaration_statements(first, n.first_token());
                } else {
                    block_variables.resize(first);
                }
            } else {
                caught = t;
            }
        } else if (result == AnalysisResult::WellFormed) {
            caught = s.type;
        }
        /* [except.handle]/10: "if the exception-declaration does not specify a name, a temporary is
           copy-initialized from the exception object": a class type by value is not analysed */
        if (result == AnalysisResult::WellFormed && !variable &&
            type_table[caught.unqualified()].kind == Type::Kind::ClassType)
            return {not_supported_because(
                        n, "except.handle",
                        "an unnamed handler catching a class by value"),
                    built};
        if (result == AnalysisResult::WellFormed &&
            abstract_class(decayed(caught)))
            result = ill_formed(declaration,
                                "the exception-declaration shall not denote "
                                "an abstract class type",
                                "except.handle");
        if (result == AnalysisResult::WellFormed &&
            type_table[caught.unqualified()].kind ==
                Type::Kind::RvalueReference)
            result = ill_formed(declaration,
                                "the exception-declaration shall not denote "
                                "an rvalue reference type",
                                "except.handle");
        caught = decayed(caught);
    }
    SemanticIndex body = {};
    if (result == AnalysisResult::WellFormed) {
        /* [basic.scope.block]/2: the handler's outermost block shall not redeclare the exception-declaration's name */
        EntityIndex handler_scope = current_scope;
        current_scope = handler_scope;
        result = worse(
            result,
            compound_statement(CompoundStatement(last_element(n.elements())),
                               handler_scope)
                .into(body));
    }
    (void)variable;
    built = make<node::Handler>(
        n.first_token(),
        {.declaration = declared, .block = body, .caught = caught});
    return {result, built};
}

} // namespace cplusplus
