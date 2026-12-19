/*
 * tree-check.h: -fcxx-dump=check-tree (doc/PLAN-cxx-sema.md 3.2, S1d): the
 * semantic tree of every well-formed definition is complete enough to be
 * lowered, and agrees with what analysis recorded.
 *
 *   - every expression analysis recorded in a well-formed declaration has
 *     a node, of the expression's type and value category;
 *   - every definition of a well-formed declaration has a tree, and every
 *     node in it has the children its kind needs (semantic_node::Kind's
 *     comments), of the right sort: a statement where a statement goes, an
 *     expression where an expression goes;
 *   - the operands of arithmetic, the conditions and the converted values
 *     are prvalues ([conv]/1's conversions all explicit), a condition of
 *     bool type ([stmt.pre]/6);
 *   - an lvalue-to-rvalue conversion's operand is a glvalue, an assignment's
 *     left operand an lvalue.
 *
 * A line per problem:
 *
 *     tree FILE:LINE:COLUMN: KIND: PROBLEM
 *
 * which vtest cxx-sema counts as a failure of the run.
 */

#include "frontend/cplusplus/print.h"

#ifndef VCC_CPLUSPLUS_DUMP_TREE_CHECK_H
#define VCC_CPLUSPLUS_DUMP_TREE_CHECK_H

namespace
{

enum class TreeSort { Expression, Initializer, Statement };

struct TreeChecker {
    const SemanticAnalysis &analysis;
    TokenStream &tokens;
    common::Buffer *out;
    size_t problems = 0;

    void problem(SemanticIndex n, const char *what)
    {
        const SemanticNode &node = analysis.semantics[n];
        SourcePosition at = tokens.position(node.at);
        print(out, "tree ", at.file_name, ":", at.line, ":", at.column, ": ",
              semantic_kind_name(node.kind), ": ", what, "\n");
        problems++;
    }

    static bool is_expression(SemanticNode::Kind k)
    {
        return (k >= SemanticNode::Kind::Constant &&
                k <= SemanticNode::Kind::MemberPointerAccess) ||
               k == SemanticNode::Kind::ConditionDeclaration ||
               /* [ext:gnu_statement_expressions] ({ ... }) */
               k == SemanticNode::Kind::StatementExpression ||
               /* [ext:clang_blocks] a block literal */
               k == SemanticNode::Kind::BlockLiteral ||
               /* T(args), a prvalue of class type ([expr.type.conv]/2) */
               k == SemanticNode::Kind::Construct ||
               (k >= SemanticNode::Kind::NewObject &&
                k <= SemanticNode::Kind::VariableSize);
    }
    static bool is_initializer(SemanticNode::Kind k)
    {
        return is_expression(k) || k == SemanticNode::Kind::Zero ||
               k == SemanticNode::Kind::InitializerList ||
               k == SemanticNode::Kind::DefaultMemberInitializer ||
               k == SemanticNode::Kind::BindReference ||
               k == SemanticNode::Kind::Construct ||
               k == SemanticNode::Kind::Destroy;
    }
    static bool is_statement(SemanticNode::Kind k)
    {
        return k >= SemanticNode::Kind::Block &&
               k <= SemanticNode::Kind::NullStatement;
    }

    /* a class prvalue an initializer list builds where an expression is
       wanted: [expr.prim.lambda.closure]/2's closure object, which its
       captures initialize, and an aggregate's T{...} bound to a reference
       ([dcl.init.ref]/5.4: held in a temporary) (class_object); one that is
       zero-initialized, T() ([dcl.init]/8) */
    bool class_object(SemanticIndex c) const
    {
        const SemanticNode &node = analysis.semantics[c];
        if (node.kind != SemanticNode::Kind::InitializerList &&
            node.kind != SemanticNode::Kind::Zero)
            return false;
        const struct Type &record =
            analysis.type_table[node.type.unqualified()];
        /* (an array's list temporary too, and a vector's elements,
           [ext:gnu_vector_size]) */
        return record.kind == Type::Kind::ClassType ||
               record.kind == Type::Kind::Array || is_vector_kind(record.kind);
    }

    bool is_bool(QualifiedType t) const
    {
        const struct Type &record = analysis.type_table[t.unqualified()];
        return record.kind == Type::Kind::Fundamental &&
               record.fundamental == FundamentalType::Bool;
    }

    /* the child of parent in field what, of sort, 0 allowed if optional */
    void child(SemanticIndex parent, SemanticIndex c, TreeSort sort,
               bool optional, const char *what)
    {
        if (!c) {
            if (!optional) {
                char message[64];
                snprintf(message, sizeof message, "no %s", what);
                problem(parent, message);
            }
            return;
        }
        if (!analysis.semantics.contains(c)) {
            problem(parent, "a child out of the tree");
            return;
        }
        SemanticNode::Kind k = analysis.semantics[c].kind;
        bool right = is_statement(k);
        if (sort == TreeSort::Expression)
            right = is_expression(k) || class_object(c);
        else if (sort == TreeSort::Initializer)
            right = is_initializer(k);
        if (!right) {
            char message[96];
            snprintf(message, sizeof message, "the %s is a %s", what,
                     semantic_kind_name(k));
            problem(parent, message);
            return;
        }
        walk(c);
    }

    bool is_binding(SemanticIndex c) const
    {
        return c && analysis.semantics.contains(c) &&
               analysis.semantics[c].kind == SemanticNode::Kind::BindReference;
    }

    void prvalue(SemanticIndex parent, SemanticIndex c, const char *what)
    {
        if (!c || !analysis.semantics.contains(c))
            return;
        if (analysis.semantics[c].category != ValueCategory::Prvalue) {
            char message[64];
            snprintf(message, sizeof message, "the %s is not a prvalue", what);
            problem(parent, message);
        }
    }

    void condition(SemanticIndex parent, SemanticIndex c)
    {
        if (!c || !analysis.semantics.contains(c))
            return;
        prvalue(parent, c, "condition");
        if (!is_bool(analysis.semantics[c].type))
            problem(parent, "the condition is not a bool");
    }

    void list(SemanticIndex parent, uint32_t first, uint32_t count,
              TreeSort sort, const char *what)
    {
        NodeList items = analysis.semantics.nodes(first);
        for (uint32_t i = 0; i < count; i++)
            child(parent, items[i], sort, false, what);
    }

    void walk(SemanticIndex n)
    {
        const SemanticNode &node = analysis.semantics[n];
        if (is_expression(node.kind) && !node.type.unqualified())
            problem(n, "no type");
        switch (node.kind) {
        case SemanticNode::Kind::None:
        case SemanticNode::Kind::Count:
            problem(n, "a node of no kind");
            break;
        case SemanticNode::Kind::Constant:
        case SemanticNode::Kind::StringLiteral:
        case SemanticNode::Kind::Zero:
            break;
        case SemanticNode::Kind::StatementExpression:
            child(n,
                  node.as<SemanticNode::Kind::StatementExpression>()
                      .substatement(),
                  TreeSort::Statement, false, "block");
            child(n,
                  node.as<SemanticNode::Kind::StatementExpression>().result(),
                  TreeSort::Expression, true, "result");
            break;
        case SemanticNode::Kind::BlockLiteral:
            child(n, node.as<SemanticNode::Kind::BlockLiteral>().closure(),
                  TreeSort::Expression, false, "closure");
            break;
        case SemanticNode::Kind::ComplexValue:
            child(n, node.as<SemanticNode::Kind::ComplexValue>().real(),
                  TreeSort::Expression, false, "real");
            child(n, node.as<SemanticNode::Kind::ComplexValue>().imaginary(),
                  TreeSort::Expression, false, "imag");
            break;
        case SemanticNode::Kind::ComplexPart:
            child(n, node.as<SemanticNode::Kind::ComplexPart>().operand(),
                  TreeSort::Expression, false, "operand");
            break;
        case SemanticNode::Kind::Entity:
            if (!node.as<SemanticNode::Kind::Entity>().entity())
                problem(n, "no entity");
            break;
        case SemanticNode::Kind::Conversion: {
            /* (a discarded int{} is its zero) */
            TreeSort operand = TreeSort::Expression;
            if (node.conversion() == ConversionKind::ToVoid)
                operand = TreeSort::Initializer;
            child(n, node.as<SemanticNode::Kind::Conversion>().operand(),
                  operand, false, "operand");
            /* ([expr.typeid]/3: the type_info of a polymorphic glvalue's
               most derived object, an lvalue) */
            bool type_identification =
                node.conversion() == ConversionKind::TypeIdentification;
            if (node.category != ValueCategory::Prvalue && !type_identification)
                problem(n, "a conversion's value is not a prvalue");
            if (node.conversion() == ConversionKind::LvalueToRvalue &&
                node.as<SemanticNode::Kind::Conversion>().operand() &&
                analysis.semantics[node.as<SemanticNode::Kind::Conversion>()
                                       .operand()]
                        .category == ValueCategory::Prvalue)
                problem(n, "the operand of an lvalue-to-rvalue conversion is "
                           "a prvalue");
            if ((node.conversion() == ConversionKind::DerivedToBase ||
                 node.conversion() == ConversionKind::BaseToDerived) &&
                (!node.as<SemanticNode::Kind::Conversion>().base_subobject() ||
                 !analysis.entity_table[node.entity_b()].base_subobject))
                problem(n, "no base subobject");
            /* the conversions of a glvalue, and the discarding of any
               value ([expr.static.cast]/6); [ext:clang_bit_cast] an array
               operand is its object */
            bool array_bit_cast =
                node.conversion() == ConversionKind::BitCast &&
                node.as<SemanticNode::Kind::Conversion>().operand() &&
                analysis.semantics.contains(
                    node.as<SemanticNode::Kind::Conversion>().operand()) &&
                analysis.type_table[analysis
                                        .semantics[node.as<SemanticNode::Kind::
                                                               Conversion>()
                                                       .operand()]
                                        .type.unqualified()]
                        .kind == Type::Kind::Array;
            if (!array_bit_cast && !type_identification &&
                node.conversion() != ConversionKind::LvalueToRvalue &&
                node.conversion() != ConversionKind::ArrayToPointer &&
                node.conversion() != ConversionKind::FunctionToPointer &&
                node.conversion() != ConversionKind::ToVoid)
                prvalue(n, node.as<SemanticNode::Kind::Conversion>().operand(),
                        "operand");
            break;
        }
        case SemanticNode::Kind::Unary:
            child(n, node.as<SemanticNode::Kind::Unary>().operand(),
                  TreeSort::Expression, false, "operand");
            prvalue(n, node.as<SemanticNode::Kind::Unary>().operand(),
                    "operand");
            break;
        case SemanticNode::Kind::Address:
        case SemanticNode::Kind::Increment:
            child(n, node.children()[0], TreeSort::Expression, false,
                  "operand");
            break;
        case SemanticNode::Kind::Indirection:
            child(n, node.as<SemanticNode::Kind::Indirection>().operand(),
                  TreeSort::Expression, false, "operand");
            prvalue(n, node.as<SemanticNode::Kind::Indirection>().operand(),
                    "operand");
            break;
        case SemanticNode::Kind::Binary:
            child(n, node.as<SemanticNode::Kind::Binary>().left(),
                  TreeSort::Expression, false, "left operand");
            child(n, node.as<SemanticNode::Kind::Binary>().right(),
                  TreeSort::Expression, false, "right operand");
            prvalue(n, node.as<SemanticNode::Kind::Binary>().left(),
                    "left operand");
            prvalue(n, node.as<SemanticNode::Kind::Binary>().right(),
                    "right operand");
            break;
        case SemanticNode::Kind::Subscript:
            child(n, node.as<SemanticNode::Kind::Subscript>().base(),
                  TreeSort::Expression, false, "left operand");
            child(n, node.as<SemanticNode::Kind::Subscript>().index(),
                  TreeSort::Expression, false, "right operand");
            /* [ext:gnu_vector_size]: a lane of a vector object is an lvalue
               of that object, which the vector operand is */
            if (!analysis.semantics.contains(
                    node.as<SemanticNode::Kind::Subscript>().base()) ||
                (!is_vector_kind(
                     analysis
                         .type_table[analysis
                                         .semantics[node.as<SemanticNode::Kind::
                                                                Subscript>()
                                                        .base()]
                                         .type.unqualified()]
                         .kind) &&
                 /* [ext:clang_matrix_type] m[i][j] likewise */
                 analysis.type_table[analysis
                                         .semantics[node.as<SemanticNode::Kind::
                                                                Subscript>()
                                                        .base()]
                                         .type.unqualified()]
                         .kind != Type::Kind::Matrix))
                prvalue(n, node.as<SemanticNode::Kind::Subscript>().base(),
                        "left operand");
            prvalue(n, node.as<SemanticNode::Kind::Subscript>().index(),
                    "right operand");
            break;
        case SemanticNode::Kind::LogicalAnd:
        case SemanticNode::Kind::LogicalOr:
            child(n, node.children()[0], TreeSort::Expression, false,
                  "left operand");
            child(n, node.children()[1], TreeSort::Expression, false,
                  "right operand");
            condition(n, node.children()[0]);
            condition(n, node.children()[1]);
            break;
        case SemanticNode::Kind::Assignment:
            child(n, node.as<SemanticNode::Kind::Assignment>().left(),
                  TreeSort::Expression, false, "left operand");
            {
                /* a member's initialization (c) may be a zero: a() */
                TreeSort stored = TreeSort::Expression;
                if (node.as<SemanticNode::Kind::Assignment>().initializes())
                    stored = TreeSort::Initializer;
                child(n, node.as<SemanticNode::Kind::Assignment>().right(),
                      stored, false, "right operand");
            }
            if (node.as<SemanticNode::Kind::Assignment>().left() &&
                analysis.semantics[node.as<SemanticNode::Kind::Assignment>()
                                       .left()]
                        .category != ValueCategory::Lvalue)
                problem(n, "the left operand is not an lvalue");
            /* (a reference member's initialization binds it) */
            if (!node.as<SemanticNode::Kind::Assignment>().initializes() ||
                !is_binding(node.as<SemanticNode::Kind::Assignment>().right()))
                prvalue(n, node.as<SemanticNode::Kind::Assignment>().right(),
                        "right operand");
            break;
        case SemanticNode::Kind::Conditional:
            child(n, node.as<SemanticNode::Kind::Conditional>().condition(),
                  TreeSort::Expression, false, "condition");
            child(
                n, node.as<SemanticNode::Kind::Conditional>().when_true(),
                TreeSort::Expression,
                !!node.as<SemanticNode::Kind::Conditional>().omitted_operand(),
                "second operand");
            /* [ext:gnu_conditional_omitted] its value */
            child(n,
                  node.as<SemanticNode::Kind::Conditional>().omitted_operand(),
                  TreeSort::Expression,
                  !!node.as<SemanticNode::Kind::Conditional>().when_true(),
                  "first operand");
            child(n, node.as<SemanticNode::Kind::Conditional>().when_false(),
                  TreeSort::Expression, false, "third operand");
            condition(n,
                      node.as<SemanticNode::Kind::Conditional>().condition());
            break;
        case SemanticNode::Kind::Comma:
            child(n, node.as<SemanticNode::Kind::Comma>().left(),
                  TreeSort::Expression, false, "left operand");
            child(n, node.as<SemanticNode::Kind::Comma>().right(),
                  TreeSort::Expression, false, "right operand");
            break;
        case SemanticNode::Kind::Call:
            child(n, node.as<SemanticNode::Kind::Call>().callee(),
                  TreeSort::Expression, false, "function");
            child(n, node.as<SemanticNode::Kind::Call>().object(),
                  TreeSort::Expression, true, "object address");
            if (node.as<SemanticNode::Kind::Call>().object())
                prvalue(n, node.as<SemanticNode::Kind::Call>().object(),
                        "object address");
            list(n, node.as<SemanticNode::Kind::Call>().arguments_first(),
                 node.as<SemanticNode::Kind::Call>().arguments_count(),
                 TreeSort::Initializer, "argument");
            break;
        case SemanticNode::Kind::Member: {
            /* (of a value-initialized class, S().b: a zero) */
            SemanticIndex object =
                node.as<SemanticNode::Kind::Member>().object();
            if (!object || !analysis.semantics.contains(object) ||
                analysis.semantics[object].kind != SemanticNode::Kind::Zero)
                child(n, object, TreeSort::Expression, false, "object");
            if (!node.as<SemanticNode::Kind::Member>().member())
                problem(n, "no member");
            break;
        }
        case SemanticNode::Kind::MemberPointer:
            if (!node.as<SemanticNode::Kind::MemberPointer>().member() ||
                !analysis.entity_table[node.entity_a()].nonstatic_member)
                problem(n, "no non-static member");
            break;
        case SemanticNode::Kind::MemberPointerAccess:
            child(n,
                  node.as<SemanticNode::Kind::MemberPointerAccess>().object(),
                  TreeSort::Expression, false, "object address");
            prvalue(n,
                    node.as<SemanticNode::Kind::MemberPointerAccess>().object(),
                    "object address");
            child(n,
                  node.as<SemanticNode::Kind::MemberPointerAccess>().pointer(),
                  TreeSort::Expression, false, "pointer to member");
            prvalue(
                n, node.as<SemanticNode::Kind::MemberPointerAccess>().pointer(),
                "pointer to member");
            break;
        case SemanticNode::Kind::BoundMemberFunction:
            /* only a call's function, which the call replaces */
            problem(n, "a bound member function outside a call");
            break;
        case SemanticNode::Kind::CompoundLiteral:
            child(n,
                  node.as<SemanticNode::Kind::CompoundLiteral>().initializer(),
                  TreeSort::Initializer, false, "initializer");
            break;
        case SemanticNode::Kind::VectorShuffle:
            child(n, node.as<SemanticNode::Kind::VectorShuffle>().left(),
                  TreeSort::Expression, false, "first vector");
            child(n, node.as<SemanticNode::Kind::VectorShuffle>().right(),
                  TreeSort::Expression, false, "second vector");
            list(n, node.as<SemanticNode::Kind::VectorShuffle>().lanes_first(),
                 node.as<SemanticNode::Kind::VectorShuffle>().lanes_count(),
                 TreeSort::Expression, "index");
            break;
        case SemanticNode::Kind::InitializerList:
            list(
                n,
                node.as<SemanticNode::Kind::InitializerList>().elements_first(),
                node.as<SemanticNode::Kind::InitializerList>().elements_count(),
                TreeSort::Initializer, "element");
            break;
        case SemanticNode::Kind::DefaultMemberInitializer:
            child(n,
                  node.as<SemanticNode::Kind::DefaultMemberInitializer>()
                      .initializer(),
                  TreeSort::Initializer, false, "initializer");
            break;
        case SemanticNode::Kind::BindReference:
            /* a reference initialized from {}: the temporary is the value
               initialization of its type, a zero ([dcl.init.list]/3.10,
               /3.11) */
            if (node.as<SemanticNode::Kind::BindReference>().operand() &&
                analysis.semantics[node.as<SemanticNode::Kind::BindReference>()
                                       .operand()]
                        .kind == SemanticNode::Kind::Zero)
                break;
            child(n, node.as<SemanticNode::Kind::BindReference>().operand(),
                  TreeSort::Expression, false, "referent");
            break;
        case SemanticNode::Kind::Construct:
            child(n, node.as<SemanticNode::Kind::Construct>().object(),
                  TreeSort::Expression, true, "object");
            if (!node.as<SemanticNode::Kind::Construct>().constructor() ||
                analysis.entity_table[node.entity_b()].special !=
                    Entity::SpecialMember::Constructor)
                problem(n, "no constructor");
            list(n, node.as<SemanticNode::Kind::Construct>().arguments_first(),
                 node.as<SemanticNode::Kind::Construct>().arguments_count(),
                 TreeSort::Initializer, "argument");
            break;
        case SemanticNode::Kind::VaArg:
            child(n, node.as<SemanticNode::Kind::VaArg>().list(),
                  TreeSort::Expression, false, "va_list");
            break;
        case SemanticNode::Kind::GnuAsmOperand:
            child(n, node.as<SemanticNode::Kind::GnuAsmOperand>().expression(),
                  TreeSort::Expression, false, "expression");
            if (node.value &&
                node.as<SemanticNode::Kind::GnuAsmOperand>().expression() &&
                analysis.semantics.contains(
                    node.as<SemanticNode::Kind::GnuAsmOperand>()
                        .expression()) &&
                analysis.semantics[node.as<SemanticNode::Kind::GnuAsmOperand>()
                                       .expression()]
                        .category != ValueCategory::Lvalue)
                problem(n, "an asm output is not an lvalue");
            break;
        case SemanticNode::Kind::SourceLocation:
        case SemanticNode::Kind::PredefinedName:
        case SemanticNode::Kind::LabelAddress:
        case SemanticNode::Kind::VariableSize:
            break;
        case SemanticNode::Kind::DefaultArgument:
            child(n,
                  node.as<SemanticNode::Kind::DefaultArgument>().initializer(),
                  TreeSort::Initializer, false, "argument");
            break;
        case SemanticNode::Kind::VtablePointerStore:
            child(n, node.as<SemanticNode::Kind::VtablePointerStore>().object(),
                  TreeSort::Expression, false, "object address");
            prvalue(n,
                    node.as<SemanticNode::Kind::VtablePointerStore>().object(),
                    "object address");
            if (!node.as<SemanticNode::Kind::VtablePointerStore>().of_class() ||
                !analysis.entity_table[node.entity_b()].details().dynamic)
                problem(n, "no dynamic class");
            break;
        case SemanticNode::Kind::Destroy:
            child(n, node.as<SemanticNode::Kind::Destroy>().object(),
                  TreeSort::Expression, false, "object");
            if (!node.as<SemanticNode::Kind::Destroy>().destructor() ||
                analysis.entity_table[node.entity_b()].special !=
                    Entity::SpecialMember::Destructor)
                problem(n, "no destructor");
            break;
        case SemanticNode::Kind::NewObject:
            child(n, node.as<SemanticNode::Kind::NewObject>().allocation(),
                  TreeSort::Expression, false, "allocation");
            child(n, node.as<SemanticNode::Kind::NewObject>().initialization(),
                  TreeSort::Initializer, true, "initialization");
            child(n, node.as<SemanticNode::Kind::NewObject>().element_count(),
                  TreeSort::Expression, true, "count");
            child(n, node.as<SemanticNode::Kind::NewObject>().deallocation(),
                  TreeSort::Expression, true, "deallocation");
            prvalue(n, node.as<SemanticNode::Kind::NewObject>().allocation(),
                    "allocation");
            break;
        case SemanticNode::Kind::Allocated:
        case SemanticNode::Kind::ArrayCount:
        case SemanticNode::Kind::ArrayIndex:
            break;
        case SemanticNode::Kind::ArraySize:
            child(n, node.as<SemanticNode::Kind::ArraySize>().elements(),
                  TreeSort::Expression, false, "count");
            prvalue(n, node.as<SemanticNode::Kind::ArraySize>().elements(),
                    "count");
            break;
        case SemanticNode::Kind::DeleteObject:
            child(n, node.as<SemanticNode::Kind::DeleteObject>().operand(),
                  TreeSort::Expression, false, "operand");
            child(n, node.as<SemanticNode::Kind::DeleteObject>().destruction(),
                  TreeSort::Initializer, true, "destruction");
            child(n, node.as<SemanticNode::Kind::DeleteObject>().deallocation(),
                  TreeSort::Expression, false, "deallocation");
            prvalue(n, node.as<SemanticNode::Kind::DeleteObject>().operand(),
                    "operand");
            break;
        case SemanticNode::Kind::ThrowException:
            child(
                n,
                node.as<SemanticNode::Kind::ThrowException>().initialization(),
                TreeSort::Initializer, true, "initialization");
            break;
        case SemanticNode::Kind::Await:
            child(n, node.as<SemanticNode::Kind::Await>().declaration(),
                  TreeSort::Statement, false, "declaration");
            child(n, node.as<SemanticNode::Kind::Await>().ready(),
                  TreeSort::Expression, false, "ready");
            child(n, node.as<SemanticNode::Kind::Await>().suspend(),
                  TreeSort::Expression, false, "suspend");
            child(n, node.as<SemanticNode::Kind::Await>().resume(),
                  TreeSort::Expression, false, "resume");
            break;
        case SemanticNode::Kind::CoroutineReturn:
            child(n,
                  node.as<SemanticNode::Kind::CoroutineReturn>().expression(),
                  TreeSort::Expression, false, "expression");
            break;
        case SemanticNode::Kind::CoroutineHandle:
        case SemanticNode::Kind::CoroutinePromise:
        case SemanticNode::Kind::ExceptionObject:
            break;
        case SemanticNode::Kind::TryStatement:
            /* (a function-try-block's: the function_body's a) */
            child(n, node.as<SemanticNode::Kind::TryStatement>().block(),
                  TreeSort::Statement, function_handlers(n),
                  "compound-statement");
            list(n,
                 node.as<SemanticNode::Kind::TryStatement>().handlers_first(),
                 node.as<SemanticNode::Kind::TryStatement>().handlers_count(),
                 TreeSort::Statement, "handler");
            break;
        case SemanticNode::Kind::Handler:
            child(n, node.as<SemanticNode::Kind::Handler>().declaration(),
                  TreeSort::Statement, true, "declaration");
            child(n, node.as<SemanticNode::Kind::Handler>().block(),
                  TreeSort::Statement, false, "compound-statement");
            break;
        case SemanticNode::Kind::Block:
        case SemanticNode::Kind::Declarations:
            if (node.kind == SemanticNode::Kind::Block)
                list(n, node.as<SemanticNode::Kind::Block>().statements_first(),
                     node.as<SemanticNode::Kind::Block>().statements_count(),
                     TreeSort::Statement, "statement");
            else
                list(n,
                     node.as<SemanticNode::Kind::Declarations>()
                         .declarations_first(),
                     node.as<SemanticNode::Kind::Declarations>()
                         .declarations_count(),
                     TreeSort::Statement, "statement");
            break;
        case SemanticNode::Kind::ExpressionStatement:
            /* a destructor's call of a subobject's destructor
               ([class.dtor]/13) is a statement of its own */
            if (node.as<SemanticNode::Kind::ExpressionStatement>()
                    .expression() &&
                analysis.semantics.contains(
                    node.as<SemanticNode::Kind::ExpressionStatement>()
                        .expression()) &&
                analysis.semantics
                        [node.as<SemanticNode::Kind::ExpressionStatement>()
                             .expression()]
                            .kind == SemanticNode::Kind::Destroy)
                child(n,
                      node.as<SemanticNode::Kind::ExpressionStatement>()
                          .expression(),
                      TreeSort::Initializer, false, "expression");
            else
                child(n,
                      node.as<SemanticNode::Kind::ExpressionStatement>()
                          .expression(),
                      TreeSort::Expression, false, "expression");
            break;
        case SemanticNode::Kind::DeclarationStatement:
            if (!node.as<SemanticNode::Kind::DeclarationStatement>().variable())
                problem(n, "no variable");
            child(n,
                  node.as<SemanticNode::Kind::DeclarationStatement>()
                      .initializer(),
                  TreeSort::Initializer, true, "initializer");
            break;
        case SemanticNode::Kind::IfStatement:
            child(n, node.as<SemanticNode::Kind::IfStatement>().init(),
                  TreeSort::Statement, true, "init-statement");
            /* (op 2: if consteval, no condition, either substatement may
               be absent) */
            if (node.op != 2) {
                child(n, node.as<SemanticNode::Kind::IfStatement>().condition(),
                      TreeSort::Expression, false, "condition");
                condition(
                    n, node.as<SemanticNode::Kind::IfStatement>().condition());
            }
            child(n, node.as<SemanticNode::Kind::IfStatement>().substatement(),
                  TreeSort::Statement, node.op == 2, "substatement");
            child(n, node.as<SemanticNode::Kind::IfStatement>().otherwise(),
                  TreeSort::Statement, true, "else");
            break;
        case SemanticNode::Kind::WhileStatement:
            child(n, node.as<SemanticNode::Kind::WhileStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            condition(
                n, node.as<SemanticNode::Kind::WhileStatement>().condition());
            child(n,
                  node.as<SemanticNode::Kind::WhileStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::DoStatement:
            child(n, node.as<SemanticNode::Kind::DoStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            child(n, node.as<SemanticNode::Kind::DoStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            condition(n,
                      node.as<SemanticNode::Kind::DoStatement>().condition());
            break;
        case SemanticNode::Kind::ArrayLoop:
            child(n, node.as<SemanticNode::Kind::ArrayLoop>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::ForStatement:
            /* none in the loop [stmt.ranged]/1 expands to: its declarations
               precede it in a block */
            child(n, node.as<SemanticNode::Kind::ForStatement>().init(),
                  TreeSort::Statement, true, "init-statement");
            child(n, node.as<SemanticNode::Kind::ForStatement>().condition(),
                  TreeSort::Expression, true, "condition");
            condition(n,
                      node.as<SemanticNode::Kind::ForStatement>().condition());
            child(n, node.as<SemanticNode::Kind::ForStatement>().step(),
                  TreeSort::Expression, true, "expression");
            child(n, node.as<SemanticNode::Kind::ForStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::SwitchStatement:
            child(n, node.as<SemanticNode::Kind::SwitchStatement>().init(),
                  TreeSort::Statement, true, "init-statement");
            child(n, node.as<SemanticNode::Kind::SwitchStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            prvalue(n,
                    node.as<SemanticNode::Kind::SwitchStatement>().condition(),
                    "condition");
            child(n,
                  node.as<SemanticNode::Kind::SwitchStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::CaseLabel:
        case SemanticNode::Kind::DefaultLabel:
        case SemanticNode::Kind::IdentifierLabel:
            child(n, node.children()[0], TreeSort::Statement, false,
                  "statement");
            break;
        case SemanticNode::Kind::ReturnStatement:
            child(n, node.as<SemanticNode::Kind::ReturnStatement>().operand(),
                  TreeSort::Initializer, true, "operand");
            break;
        case SemanticNode::Kind::IndirectGotoStatement:
            child(
                n,
                node.as<SemanticNode::Kind::IndirectGotoStatement>().address(),
                TreeSort::Expression, false, "address");
            prvalue(
                n,
                node.as<SemanticNode::Kind::IndirectGotoStatement>().address(),
                "address");
            break;
        case SemanticNode::Kind::GotoStatement:
        case SemanticNode::Kind::BreakStatement:
        case SemanticNode::Kind::ContinueStatement:
        case SemanticNode::Kind::NullStatement:
            break;
        case SemanticNode::Kind::AssumeStatement:
            child(n, node.as<SemanticNode::Kind::AssumeStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            prvalue(n,
                    node.as<SemanticNode::Kind::AssumeStatement>().condition(),
                    "condition");
            break;
        case SemanticNode::Kind::GnuAsmStatement:
            list(
                n,
                node.as<SemanticNode::Kind::GnuAsmStatement>().operands_first(),
                node.as<SemanticNode::Kind::GnuAsmStatement>().operands_count(),
                TreeSort::Expression, "operand");
            break;
        case SemanticNode::Kind::ConditionDeclaration:
            child(n,
                  node.as<SemanticNode::Kind::ConditionDeclaration>()
                      .declaration(),
                  TreeSort::Statement, false, "declaration");
            child(
                n,
                node.as<SemanticNode::Kind::ConditionDeclaration>().condition(),
                TreeSort::Expression, false, "value");
            break;
        case SemanticNode::Kind::FunctionBody:
            if (!node.as<SemanticNode::Kind::FunctionBody>().block() ||
                analysis.semantics[node.as<SemanticNode::Kind::FunctionBody>()
                                       .block()]
                        .kind != SemanticNode::Kind::Block)
                problem(n, "no outermost block");
            else
                walk(node.as<SemanticNode::Kind::FunctionBody>().block());
            child(n,
                  node.as<SemanticNode::Kind::FunctionBody>()
                      .member_initializers(),
                  TreeSort::Statement, true, "member initializations");
            child(n, node.as<SemanticNode::Kind::FunctionBody>().destructions(),
                  TreeSort::Statement, true, "subobject destructions");
            child(n, node.as<SemanticNode::Kind::FunctionBody>().handlers(),
                  TreeSort::Statement, true, "function-try-block handlers");
            break;
        }
    }
    /* whether try_statement n is a function_body's d */
    bool function_handlers(SemanticIndex n) const
    {
        const SemanticNode &t = analysis.semantics[n];
        return t.kind == SemanticNode::Kind::TryStatement &&
               !t.as<SemanticNode::Kind::TryStatement>().block();
    }
};

/* whether the declaration's tree is complete: well-formed, with no
   construct refused inside it (a template-declaration's in-class explicit
   specialization whose body analysis could not decide is one that is) */
bool declaration_complete(const SemanticAnalysis &analysis,
                          NodeIndex declaration)
{
    /* (one refused later, when a class that holds it was instantiated, is
       recorded against the declaration's node) */
    for (const UnsupportedConstruct &u : analysis.unsupported)
        if (u.node.index() == declaration)
            return false;
    for (const AnalysedDeclaration &d : analysis.declarations)
        if (d.node == declaration)
            return d.result == AnalysisResult::WellFormed && !d.has_unsupported;
    return false;
}

size_t check_tree(const SemanticAnalysis &analysis, const SyntaxTree &tree,
                  TokenStream &tokens, common::Buffer *out)
{
    TreeChecker checker{.analysis = analysis, .tokens = tokens, .out = out};
    size_t j = 0;
    for (const AnalysedExpression &x : analysis.expressions) {
        while (j < analysis.declarations.size() &&
               analysis.declarations[j].node != x.declaration)
            j++;
        if (j == analysis.declarations.size())
            break;
        if (analysis.declarations[j].result != AnalysisResult::WellFormed ||
            analysis.declarations[j].has_unsupported)
            continue;
        SemanticIndex n = x.meaning.node;
        if (!n) {
            TokenIndex at = x.at.token();
            if (!x.at.is_token())
                at = tree[x.at.index()].first_token;
            SourcePosition p = tokens.position(at);
            print(out, "tree ", p.file_name, ":", p.line, ":", p.column,
                  ": an expression without a node\n");
            checker.problems++;
            continue;
        }
        const SemanticNode &node = analysis.semantics[n];
        if (!(node.type == x.meaning.type))
            checker.problem(n, "the node's type is not the expression's");
        if (node.category != x.meaning.category)
            checker.problem(n, "the node's value category is not the "
                               "expression's");
    }
    for (const SemanticAnalysis::DefinitionRecord &d : analysis.definitions) {
        if (!declaration_complete(analysis, d.declaration))
            continue;
        /* a system header's inline function whose body is not supported
           is left undefined (defer_unsupported_body): its tree is partial */
        if (analysis.entity_table[d.entity].details().unsupported_body)
            continue;
        SemanticIndex root = analysis.entity_table[d.entity].definition;
        if (!root) {
            SourcePosition p = tokens.position(tree[d.declaration].first_token);
            print(out, "tree ", p.file_name, ":", p.line, ":", p.column,
                  ": a definition without a tree\n");
            checker.problems++;
            continue;
        }
        checker.walk(root);
    }
    return checker.problems;
}

/*
 * -dump-tree: each definition's tree, a node per line, indented by depth:
 *
 *     KIND[/OP] LINE:COLUMN [TYPE CATEGORY] [=VALUE] [entity #N]
 *
 * with the type in the claims' encoding (type-claims.h).
 */
void dump_node(const SemanticAnalysis &analysis, TokenStream &tokens,
               SemanticIndex n, unsigned depth, common::Buffer *out)
{
    const SemanticNode &node = analysis.semantics[n];
    for (unsigned i = 0; i < depth; i++)
        common::buffer_string_append(out, "  ");
    SourcePosition at = tokens.position(node.at);
    print(out, semantic_kind_name(node.kind));
    if (node.op)
        print(out, "/", node.op);
    print(out, " ", at.line, ":", at.column);
    bool expression = TreeChecker::is_initializer(node.kind);
    if (expression) {
        common::buffer_string_append(out, " ");
        if (!write_expression_claim(analysis.type_table, node.type,
                                    node.category, out))
            common::buffer_string_append(out, "?");
    }
    if (node.kind == SemanticNode::Kind::Constant ||
        node.kind == SemanticNode::Kind::CaseLabel)
        print(out, " =", static_cast<unsigned long long>(node.value));
    bool a_is_entity = node.kind == SemanticNode::Kind::Entity ||
                       node.kind == SemanticNode::Kind::MemberPointer ||
                       node.kind == SemanticNode::Kind::DeclarationStatement;
    if (a_is_entity)
        print(out, " entity #", node.entity_a().index());
    common::buffer_string_append(out, "\n");
    /* (0 where a slot holds no node of this kind) */
    for (SemanticIndex child : node.children())
        if (child && analysis.semantics.contains(child))
            dump_node(analysis, tokens, child, depth + 1, out);
    if (node.kind == SemanticNode::Kind::FunctionBody) {
        for (unsigned i = 0; i <= depth; i++)
            common::buffer_string_append(out, "  ");
        common::buffer_string_append(out, "parameters");
        for (uint32_t i = 0;
             i < node.as<SemanticNode::Kind::FunctionBody>().parameters_count();
             i++)
            print(out, " #",
                  analysis.semantics.items(
                      node.as<SemanticNode::Kind::FunctionBody>()
                          .parameters_first())[i]);
        common::buffer_string_append(out, "\n");
        return;
    }
    for (SemanticIndex child : analysis.semantics.nodes(node.list_first()))
        dump_node(analysis, tokens, child, depth + 1, out);
}

void dump_tree(const SemanticAnalysis &analysis, TokenStream &tokens,
               common::Buffer *out)
{
    for (const SemanticAnalysis::DefinitionRecord &d : analysis.definitions) {
        SemanticIndex root = analysis.entity_table[d.entity].definition;
        print(out, "definition of entity #", d.entity.index(), "\n");
        if (root)
            dump_node(analysis, tokens, root, 1, out);
    }
}

} // namespace

#endif
