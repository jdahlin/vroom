/*
 * source-location.cpp: [ext:clang_source_location] (clang Language
 * Extensions, Source location builtins): __builtin_source_location(), the
 * primitive of libc++'s std::source_location::current
 * ([support.srcloc.cons]/1), and __builtin_FILE(), __builtin_FILE_NAME(),
 * __builtin_FUNCTION(), __builtin_LINE() and __builtin_COLUMN(), the
 * values it is made of.
 *
 *     primary-expression:
 *         clang-source-location-expression
 *
 *     clang-source-location-expression:
 *         __builtin_source_location ( )
 *         __builtin_FILE ( )
 *         __builtin_FILE_NAME ( )
 *         __builtin_FUNCTION ( )
 *         __builtin_LINE ( )
 *         __builtin_COLUMN ( )
 *
 * The values are those of the place the builtin is written at, except in
 * a default argument ([dcl.fct.default]/5, "evaluated each time the
 * function is called"), where they are those of the call that uses it (as
 * std::source_location::current's default argument is written), and in a
 * default member initializer, where they are those of the constructor that
 * uses it (not of an aggregate initialization's: declaration/initializer.cpp
 * analyses those, and gives them their own).  __builtin_LINE and
 * __builtin_COLUMN are unsigned int; the others const char*.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [ext:clang_source_location] a prvalue of type "pointer to const
   std::source_location::__impl", which must be declared before; "a
   pointer to a global object holding the file name, function name, line
   and column" of the place it is evaluated at.  Only its type is
   analysed (decltype of it, libc++'s __bsl_ty): the object it points to
   is not made yet */
AnalysisResult
SemanticAnalysis::clang_source_location_object(SyntaxRef n,
                                               ExpressionMeaning &m)
{
    Optional<sema::Declared> impl;
    const Optional<sema::Scope> std_ = std_scope();
    if (std_) {
        const Optional<sema::Declared> named =
            lookup_in_namespace(
                std_.value(),
                tokens.files.identifiers.intern("source_location", 15) + 1,
                LookupFilter::Types)
                .entity;
        if (named &&
            entity_table[named.value()].kind == Entity::Kind::ClassType)
            impl = scope_at(index_of(named))
                       .find(tokens.files.identifiers.intern("__impl", 6) + 1,
                             LookupFilter::Types);
    }
    if (!impl || entity_table[impl.value()].kind != Entity::Kind::ClassType)
        return ill_formed(n,
                          "'std::source_location::__impl' must be defined "
                          "before '__builtin_source_location' is called",
                          "ext.clang");
    QualifiedType object = QualifiedType::make(
        type_table.of_entity(Type::Kind::ClassType, index_of(impl)), cv_const);
    m = ExpressionMeaning();
    m.type = QualifiedType::make(type_table.pointer_to(object), cv_none);
    m.category = ValueCategory::Prvalue;
    m.evaluation = Constness::Unknown;
    source_location_uses++;
    TokenIndex at = n.first_token();
    if (!call_site_depth && source_location_at)
        at = source_location_at;
    if (call_site_depth)
        call_site_nodes++;
    /* (its function name is __PRETTY_FUNCTION__'s text) */
    else if (function_state.function)
        keep_pretty_function(function_state.function.value());
    m.node =
        expression_node(SemanticNode::Kind::SourceLocation, m, at, 0,
                        index_of(function_state.function),
                        static_cast<uint8_t>(SourceLocationBuiltin::Object));
    return AnalysisResult::WellFormed;
}

/* [ext:clang_source_location] __builtin_LINE() and the others.  Where it is
   written, the place is known: a line and a column are constants, and a
   file name and a function name a node lowering makes the string of.  In a
   default argument ([dcl.fct.default]/5) the place is the call's, which
   is not known until a call uses the argument: a node for each, which
   bind_call_site gives that call's place */
AnalysisResult SemanticAnalysis::clang_source_location(SyntaxRef n,
                                                       ExpressionMeaning &m)
{
    TokenIndex first = n.first_token();
    OwnedBuffer spelling;
    tokens.spelling(first, spelling.get());
    static const struct {
        const char *name;
        SourceLocationBuiltin builtin;
    } builtins[] = {
        {.name = "__builtin_FILE", .builtin = SourceLocationBuiltin::File},
        {.name = "__builtin_FILE_NAME",
         .builtin = SourceLocationBuiltin::FileName},
        {.name = "__builtin_FUNCTION",
         .builtin = SourceLocationBuiltin::Function},
        {.name = "__builtin_LINE", .builtin = SourceLocationBuiltin::Line},
        {.name = "__builtin_COLUMN", .builtin = SourceLocationBuiltin::Column},
    };
    if (spelling.size() == 17 &&
        !memcmp(spelling.data(), "__builtin_FUNCSIG", 17))
        return not_supported_because(n, "ext.clang", "__builtin_FUNCSIG");
    bool found = false;
    SourceLocationBuiltin which = SourceLocationBuiltin::File;
    for (const auto &b : builtins)
        if (spelling.size() == strlen(b.name) &&
            !memcmp(spelling.data(), b.name, spelling.size())) {
            found = true;
            which = b.builtin;
        }
    if (!found)
        return clang_source_location_object(n, m);
    /* [cpp.replace]: in a macro's argument the place clang gives is the end
       of the outermost invocation, which a token does not know: a
       builtin on another line than the macro's name is not analysed (one
       in the macro's replacement list, or on its line, has the
       invocation's place) */
    const PreprocessingToken written = tokens.preprocessing(first);
    if (written.expansion && written.location > written.expansion) {
        SourcePosition in_argument = tokens.files.position(written.location);
        SourcePosition of_macro = tokens.files.position(written.expansion);
        if (!strcmp(in_argument.file_name, of_macro.file_name) &&
            in_argument.line != of_macro.line)
            return not_supported_because(
                n, "cpp.replace",
                "__builtin_source_location with a macro argument on another "
                "line than the macro name");
    }
    bool numeric = which == SourceLocationBuiltin::Line ||
                   which == SourceLocationBuiltin::Column;
    m = ExpressionMeaning();
    m.category = ValueCategory::Prvalue;
    source_location_uses++;
    if (numeric) {
        m.type = QualifiedType::make(
            type_table.fundamental(FundamentalType::UnsignedInt), cv_none);
    } else {
        QualifiedType character = QualifiedType::make(
            type_table.fundamental(FundamentalType::Char), cv_const);
        m.type = QualifiedType::make(type_table.pointer_to(character), cv_none);
    }
    /* a string's address is no constant analysis folds */
    m.evaluation = Constness::Unknown;
    if (!call_site_depth && numeric) {
        TokenIndex at = first;
        if (source_location_at)
            at = source_location_at;
        SourcePosition p = tokens.position(at);
        m.evaluation = Constness::Constant;
        m.value = p.line;
        if (which == SourceLocationBuiltin::Column)
            m.value = p.column;
        m.node = expression_node(SemanticNode::Kind::Constant, m, first);
        return AnalysisResult::WellFormed;
    }
    TokenIndex at = first;
    if (!call_site_depth && source_location_at)
        at = source_location_at;
    if (call_site_depth)
        call_site_nodes++;
    m.node = expression_node(SemanticNode::Kind::SourceLocation, m, at, 0,
                             index_of(function_state.function),
                             static_cast<uint8_t>(which));
    return AnalysisResult::WellFormed;
}

/* [dcl.fct.default]/5: a default argument that made source_location nodes
   from `nodes_before` on is wrapped, so that each call may bind them */
SemanticIndex SemanticAnalysis::wrap_call_site(SemanticIndex node,
                                               TokenIndex at,
                                               uint32_t nodes_before)
{
    if (call_site_nodes == nodes_before)
        return node;
    SemanticNode wrapper = semantics[node];
    wrapper.kind = SemanticNode::Kind::DefaultArgument;
    wrapper.evaluation = Constness::Unknown;
    wrapper.at = at;
    /* (and no list: a call's arguments, in c and d, are the wrapped node's) */
    wrapper.set_slots({.a = node});

    wrapper.value = 0;
    wrapper.op = 0;
    return semantics.add(wrapper);
}

/* a call's use of a default argument: the argument bound to the call (the
   function the call is in, and where) */
SemanticIndex SemanticAnalysis::bind_call_site(SemanticIndex node,
                                               TokenIndex call)
{
    if (semantics[node].kind != SemanticNode::Kind::DefaultArgument)
        return node;
    if (call_site_depth)
        call_site_nodes++;
    /* (a builtin used through it, as one written there: in a default
       member initializer the place is the constructor's) */
    source_location_uses++;
    if (!call_site_depth && function_state.function)
        keep_pretty_function(function_state.function.value());
    SemanticNode bound = semantics[node];
    bound.at = call;
    if (!call_site_depth && source_location_at)
        bound.at = source_location_at;
    bound.set_entity_b(index_of(function_state.function));
    return semantics.add(bound);
}

} // namespace cplusplus
