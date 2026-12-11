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
 * which bench/cxx-sema.py counts as a failure of the run.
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
        return (k >= node::Constant && k <= node::MemberPointerAccess) ||
               k == node::ConditionDeclaration ||
               /* [ext:gnu_statement_expressions] ({ ... }) */
               k == node::StatementExpression ||
               /* T(args), a prvalue of class type ([expr.type.conv]/2) */
               k == node::Construct ||
               (k >= node::NewObject && k <= node::VariableSize);
    }
    static bool is_initializer(SemanticNode::Kind k)
    {
        return is_expression(k) || k == node::Zero ||
               k == node::InitializerList ||
               k == node::DefaultMemberInitializer ||
               k == node::BindReference || k == node::Construct ||
               k == node::Destroy;
    }
    static bool is_statement(SemanticNode::Kind k)
    {
        return k >= node::Block && k <= node::NullStatement;
    }

    /* a class prvalue an initializer list builds where an expression is
       wanted: [expr.prim.lambda.closure]/2's closure object, which its
       captures initialize, and an aggregate's T{...} bound to a reference
       ([dcl.init.ref]/5.4: held in a temporary) (class_object) */
    bool class_object(SemanticIndex c) const
    {
        const SemanticNode &node = analysis.semantics[c];
        if (node.kind != node::InitializerList)
            return false;
        const struct Type &record =
            analysis.type_table[node.type.unqualified()];
        /* (an array's list temporary too) */
        return record.kind == Type::Kind::ClassType ||
               record.kind == Type::Kind::Array;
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
        case node::None:
        case SemanticNode::Kind::Count:
            problem(n, "a node of no kind");
            break;
        case node::Constant:
        case node::StringLiteral:
        case node::Zero:
            break;
        case node::StatementExpression:
            child(n, node.as<node::StatementExpression>().substatement(),
                  TreeSort::Statement, false, "block");
            child(n, node.as<node::StatementExpression>().result(),
                  TreeSort::Expression, true, "result");
            break;
        case node::ComplexValue:
            child(n, node.as<node::ComplexValue>().real(), TreeSort::Expression,
                  false, "real");
            child(n, node.as<node::ComplexValue>().imaginary(),
                  TreeSort::Expression, false, "imag");
            break;
        case node::ComplexPart:
            child(n, node.as<node::ComplexPart>().operand(),
                  TreeSort::Expression, false, "operand");
            break;
        case node::Entity:
            if (!node.as<node::Entity>().entity())
                problem(n, "no entity");
            break;
        case node::Conversion: {
            /* (a discarded int{} is its zero) */
            TreeSort operand = TreeSort::Expression;
            if (node.conversion() == ConversionKind::ToVoid)
                operand = TreeSort::Initializer;
            child(n, node.as<node::Conversion>().operand(), operand, false,
                  "operand");
            if (node.category != ValueCategory::Prvalue)
                problem(n, "a conversion's value is not a prvalue");
            if (node.conversion() == ConversionKind::LvalueToRvalue &&
                node.as<node::Conversion>().operand() &&
                analysis.semantics[node.as<node::Conversion>().operand()]
                        .category == ValueCategory::Prvalue)
                problem(n, "the operand of an lvalue-to-rvalue conversion is "
                           "a prvalue");
            if ((node.conversion() == ConversionKind::DerivedToBase ||
                 node.conversion() == ConversionKind::BaseToDerived) &&
                (!node.as<node::Conversion>().base_subobject() ||
                 !analysis
                      .entity_table[node.as<node::Conversion>()
                                        .base_subobject()]
                      .base_subobject))
                problem(n, "no base subobject");
            /* the conversions of a glvalue, and the discarding of any
               value ([expr.static.cast]/6); [ext:clang_bit_cast] an array
               operand is its object */
            bool array_bit_cast =
                node.conversion() == ConversionKind::BitCast &&
                node.as<node::Conversion>().operand() &&
                analysis.semantics.contains(
                    node.as<node::Conversion>().operand()) &&
                analysis.type_table
                        [analysis
                             .semantics[node.as<node::Conversion>().operand()]
                             .type.unqualified()]
                            .kind == Type::Kind::Array;
            if (!array_bit_cast &&
                node.conversion() != ConversionKind::LvalueToRvalue &&
                node.conversion() != ConversionKind::ArrayToPointer &&
                node.conversion() != ConversionKind::FunctionToPointer &&
                node.conversion() != ConversionKind::ToVoid)
                prvalue(n, node.as<node::Conversion>().operand(), "operand");
            break;
        }
        case node::Unary:
            child(n, node.as<node::Unary>().operand(), TreeSort::Expression,
                  false, "operand");
            prvalue(n, node.as<node::Unary>().operand(), "operand");
            break;
        case node::Address:
        case node::Increment:
            child(n, node.children()[0], TreeSort::Expression, false,
                  "operand");
            break;
        case node::Indirection:
            child(n, node.as<node::Indirection>().operand(),
                  TreeSort::Expression, false, "operand");
            prvalue(n, node.as<node::Indirection>().operand(), "operand");
            break;
        case node::Binary:
            child(n, node.as<node::Binary>().left(), TreeSort::Expression,
                  false, "left operand");
            child(n, node.as<node::Binary>().right(), TreeSort::Expression,
                  false, "right operand");
            prvalue(n, node.as<node::Binary>().left(), "left operand");
            prvalue(n, node.as<node::Binary>().right(), "right operand");
            break;
        case node::Subscript:
            child(n, node.as<node::Subscript>().base(), TreeSort::Expression,
                  false, "left operand");
            child(n, node.as<node::Subscript>().index(), TreeSort::Expression,
                  false, "right operand");
            /* [ext:gnu_vector_size]: a lane of a vector object is an lvalue
               of that object, which the vector operand is */
            if (!analysis.semantics.contains(
                    node.as<node::Subscript>().base()) ||
                !is_vector_kind(
                    analysis
                        .type_table
                            [analysis
                                 .semantics[node.as<node::Subscript>().base()]
                                 .type.unqualified()]
                        .kind))
                prvalue(n, node.as<node::Subscript>().base(), "left operand");
            prvalue(n, node.as<node::Subscript>().index(), "right operand");
            break;
        case node::LogicalAnd:
        case node::LogicalOr:
            child(n, node.children()[0], TreeSort::Expression, false,
                  "left operand");
            child(n, node.children()[1], TreeSort::Expression, false,
                  "right operand");
            condition(n, node.children()[0]);
            condition(n, node.children()[1]);
            break;
        case node::Assignment:
            child(n, node.as<node::Assignment>().left(), TreeSort::Expression,
                  false, "left operand");
            {
                /* a member's initialization (c) may be a zero: a() */
                TreeSort stored = TreeSort::Expression;
                if (node.as<node::Assignment>().initializes())
                    stored = TreeSort::Initializer;
                child(n, node.as<node::Assignment>().right(), stored, false,
                      "right operand");
            }
            if (node.as<node::Assignment>().left() &&
                analysis.semantics[node.as<node::Assignment>().left()]
                        .category != ValueCategory::Lvalue)
                problem(n, "the left operand is not an lvalue");
            prvalue(n, node.as<node::Assignment>().right(), "right operand");
            break;
        case node::Conditional:
            child(n, node.as<node::Conditional>().condition(),
                  TreeSort::Expression, false, "condition");
            child(n, node.as<node::Conditional>().when_true(),
                  TreeSort::Expression,
                  !!node.as<node::Conditional>().omitted_operand(),
                  "second operand");
            /* [ext:gnu_conditional_omitted] its value */
            child(n, node.as<node::Conditional>().omitted_operand(),
                  TreeSort::Expression,
                  !!node.as<node::Conditional>().when_true(), "first operand");
            child(n, node.as<node::Conditional>().when_false(),
                  TreeSort::Expression, false, "third operand");
            condition(n, node.as<node::Conditional>().condition());
            break;
        case node::Comma:
            child(n, node.as<node::Comma>().left(), TreeSort::Expression, false,
                  "left operand");
            child(n, node.as<node::Comma>().right(), TreeSort::Expression,
                  false, "right operand");
            break;
        case node::Call:
            child(n, node.as<node::Call>().callee(), TreeSort::Expression,
                  false, "function");
            child(n, node.as<node::Call>().object(), TreeSort::Expression, true,
                  "object address");
            if (node.as<node::Call>().object())
                prvalue(n, node.as<node::Call>().object(), "object address");
            list(n, node.as<node::Call>().arguments_first(),
                 node.as<node::Call>().arguments_count(), TreeSort::Initializer,
                 "argument");
            break;
        case node::Member: {
            /* (of a value-initialized class, S().b: a zero) */
            SemanticIndex object = node.as<node::Member>().object();
            if (!object || !analysis.semantics.contains(object) ||
                analysis.semantics[object].kind != node::Zero)
                child(n, object, TreeSort::Expression, false, "object");
            if (!node.as<node::Member>().member())
                problem(n, "no member");
            break;
        }
        case node::MemberPointer:
            if (!node.as<node::MemberPointer>().member() ||
                !analysis.entity_table[node.as<node::MemberPointer>().member()]
                     .nonstatic_member)
                problem(n, "no non-static member");
            break;
        case node::MemberPointerAccess:
            child(n, node.as<node::MemberPointerAccess>().object(),
                  TreeSort::Expression, false, "object address");
            prvalue(n, node.as<node::MemberPointerAccess>().object(),
                    "object address");
            child(n, node.as<node::MemberPointerAccess>().pointer(),
                  TreeSort::Expression, false, "pointer to member");
            prvalue(n, node.as<node::MemberPointerAccess>().pointer(),
                    "pointer to member");
            break;
        case node::BoundMemberFunction:
            /* only a call's function, which the call replaces */
            problem(n, "a bound member function outside a call");
            break;
        case node::CompoundLiteral:
            child(n, node.as<node::CompoundLiteral>().initializer(),
                  TreeSort::Initializer, false, "initializer");
            break;
        case node::VectorShuffle:
            child(n, node.as<node::VectorShuffle>().left(),
                  TreeSort::Expression, false, "first vector");
            child(n, node.as<node::VectorShuffle>().right(),
                  TreeSort::Expression, false, "second vector");
            list(n, node.as<node::VectorShuffle>().lanes_first(),
                 node.as<node::VectorShuffle>().lanes_count(),
                 TreeSort::Expression, "index");
            break;
        case node::InitializerList:
            list(n, node.as<node::InitializerList>().elements_first(),
                 node.as<node::InitializerList>().elements_count(),
                 TreeSort::Initializer, "element");
            break;
        case node::DefaultMemberInitializer:
            child(n, node.as<node::DefaultMemberInitializer>().initializer(),
                  TreeSort::Initializer, false, "initializer");
            break;
        case node::BindReference:
            /* a reference initialized from {}: the temporary is the value
               initialization of its type, a zero ([dcl.init.list]/3.10,
               /3.11) */
            if (node.as<node::BindReference>().operand() &&
                analysis.semantics[node.as<node::BindReference>().operand()]
                        .kind == node::Zero)
                break;
            child(n, node.as<node::BindReference>().operand(),
                  TreeSort::Expression, false, "referent");
            break;
        case node::Construct:
            child(n, node.as<node::Construct>().object(), TreeSort::Expression,
                  true, "object");
            if (!node.as<node::Construct>().constructor() ||
                analysis.entity_table[node.as<node::Construct>().constructor()]
                        .special != Entity::SpecialMember::Constructor)
                problem(n, "no constructor");
            list(n, node.as<node::Construct>().arguments_first(),
                 node.as<node::Construct>().arguments_count(),
                 TreeSort::Initializer, "argument");
            break;
        case node::VaArg:
            child(n, node.as<node::VaArg>().list(), TreeSort::Expression, false,
                  "va_list");
            break;
        case node::GnuAsmOperand:
            child(n, node.as<node::GnuAsmOperand>().expression(),
                  TreeSort::Expression, false, "expression");
            if (node.value && node.as<node::GnuAsmOperand>().expression() &&
                analysis.semantics.contains(
                    node.as<node::GnuAsmOperand>().expression()) &&
                analysis.semantics[node.as<node::GnuAsmOperand>().expression()]
                        .category != ValueCategory::Lvalue)
                problem(n, "an asm output is not an lvalue");
            break;
        case node::SourceLocation:
        case node::PredefinedName:
        case node::LabelAddress:
        case node::VariableSize:
            break;
        case node::DefaultArgument:
            child(n, node.as<node::DefaultArgument>().initializer(),
                  TreeSort::Initializer, false, "argument");
            break;
        case node::VtablePointerStore:
            child(n, node.as<node::VtablePointerStore>().object(),
                  TreeSort::Expression, false, "object address");
            prvalue(n, node.as<node::VtablePointerStore>().object(),
                    "object address");
            if (!node.as<node::VtablePointerStore>().of_class() ||
                !analysis
                     .entity_table[node.as<node::VtablePointerStore>()
                                       .of_class()]
                     .details()
                     .dynamic)
                problem(n, "no dynamic class");
            break;
        case node::Destroy:
            child(n, node.as<node::Destroy>().object(), TreeSort::Expression,
                  false, "object");
            if (!node.as<node::Destroy>().destructor() ||
                analysis.entity_table[node.as<node::Destroy>().destructor()]
                        .special != Entity::SpecialMember::Destructor)
                problem(n, "no destructor");
            break;
        case node::NewObject:
            child(n, node.as<node::NewObject>().allocation(),
                  TreeSort::Expression, false, "allocation");
            child(n, node.as<node::NewObject>().initialization(),
                  TreeSort::Initializer, true, "initialization");
            child(n, node.as<node::NewObject>().element_count(),
                  TreeSort::Expression, true, "count");
            child(n, node.as<node::NewObject>().deallocation(),
                  TreeSort::Expression, true, "deallocation");
            prvalue(n, node.as<node::NewObject>().allocation(), "allocation");
            break;
        case node::Allocated:
        case node::ArrayCount:
        case node::ArrayIndex:
            break;
        case node::ArraySize:
            child(n, node.as<node::ArraySize>().elements(),
                  TreeSort::Expression, false, "count");
            prvalue(n, node.as<node::ArraySize>().elements(), "count");
            break;
        case node::DeleteObject:
            child(n, node.as<node::DeleteObject>().operand(),
                  TreeSort::Expression, false, "operand");
            child(n, node.as<node::DeleteObject>().destruction(),
                  TreeSort::Initializer, true, "destruction");
            child(n, node.as<node::DeleteObject>().deallocation(),
                  TreeSort::Expression, false, "deallocation");
            prvalue(n, node.as<node::DeleteObject>().operand(), "operand");
            break;
        case node::ThrowException:
            child(n, node.as<node::ThrowException>().initialization(),
                  TreeSort::Initializer, true, "initialization");
            break;
        case node::ExceptionObject:
            break;
        case node::TryStatement:
            /* (a function-try-block's: the function_body's a) */
            child(n, node.as<node::TryStatement>().block(), TreeSort::Statement,
                  function_handlers(n), "compound-statement");
            list(n, node.as<node::TryStatement>().handlers_first(),
                 node.as<node::TryStatement>().handlers_count(),
                 TreeSort::Statement, "handler");
            break;
        case node::Handler:
            child(n, node.as<node::Handler>().declaration(),
                  TreeSort::Statement, true, "declaration");
            child(n, node.as<node::Handler>().block(), TreeSort::Statement,
                  false, "compound-statement");
            break;
        case node::Block:
        case node::Declarations:
            if (node.kind == node::Block)
                list(n, node.as<node::Block>().statements_first(),
                     node.as<node::Block>().statements_count(),
                     TreeSort::Statement, "statement");
            else
                list(n, node.as<node::Declarations>().declarations_first(),
                     node.as<node::Declarations>().declarations_count(),
                     TreeSort::Statement, "statement");
            break;
        case node::ExpressionStatement:
            /* a destructor's call of a subobject's destructor
               ([class.dtor]/13) is a statement of its own */
            if (node.as<node::ExpressionStatement>().expression() &&
                analysis.semantics.contains(
                    node.as<node::ExpressionStatement>().expression()) &&
                analysis.semantics[node.as<node::ExpressionStatement>()
                                       .expression()]
                        .kind == node::Destroy)
                child(n, node.as<node::ExpressionStatement>().expression(),
                      TreeSort::Initializer, false, "expression");
            else
                child(n, node.as<node::ExpressionStatement>().expression(),
                      TreeSort::Expression, false, "expression");
            break;
        case node::DeclarationStatement:
            if (!node.as<node::DeclarationStatement>().variable())
                problem(n, "no variable");
            child(n, node.as<node::DeclarationStatement>().initializer(),
                  TreeSort::Initializer, true, "initializer");
            break;
        case node::IfStatement:
            child(n, node.as<node::IfStatement>().init(), TreeSort::Statement,
                  true, "init-statement");
            /* (op 2: if consteval, no condition, either substatement may
               be absent) */
            if (node.op != 2) {
                child(n, node.as<node::IfStatement>().condition(),
                      TreeSort::Expression, false, "condition");
                condition(n, node.as<node::IfStatement>().condition());
            }
            child(n, node.as<node::IfStatement>().substatement(),
                  TreeSort::Statement, node.op == 2, "substatement");
            child(n, node.as<node::IfStatement>().otherwise(),
                  TreeSort::Statement, true, "else");
            break;
        case node::WhileStatement:
            child(n, node.as<node::WhileStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            condition(n, node.as<node::WhileStatement>().condition());
            child(n, node.as<node::WhileStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case node::DoStatement:
            child(n, node.as<node::DoStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            child(n, node.as<node::DoStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            condition(n, node.as<node::DoStatement>().condition());
            break;
        case node::ArrayLoop:
            child(n, node.as<node::ArrayLoop>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case node::ForStatement:
            /* none in the loop [stmt.ranged]/1 expands to: its declarations
               precede it in a block */
            child(n, node.as<node::ForStatement>().init(), TreeSort::Statement,
                  true, "init-statement");
            child(n, node.as<node::ForStatement>().condition(),
                  TreeSort::Expression, true, "condition");
            condition(n, node.as<node::ForStatement>().condition());
            child(n, node.as<node::ForStatement>().step(), TreeSort::Expression,
                  true, "expression");
            child(n, node.as<node::ForStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case node::SwitchStatement:
            child(n, node.as<node::SwitchStatement>().init(),
                  TreeSort::Statement, true, "init-statement");
            child(n, node.as<node::SwitchStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            prvalue(n, node.as<node::SwitchStatement>().condition(),
                    "condition");
            child(n, node.as<node::SwitchStatement>().substatement(),
                  TreeSort::Statement, false, "substatement");
            break;
        case node::CaseLabel:
        case node::DefaultLabel:
        case node::IdentifierLabel:
            child(n, node.children()[0], TreeSort::Statement, false,
                  "statement");
            break;
        case node::ReturnStatement:
            child(n, node.as<node::ReturnStatement>().operand(),
                  TreeSort::Initializer, true, "operand");
            break;
        case node::IndirectGotoStatement:
            child(n, node.as<node::IndirectGotoStatement>().address(),
                  TreeSort::Expression, false, "address");
            prvalue(n, node.as<node::IndirectGotoStatement>().address(),
                    "address");
            break;
        case node::GotoStatement:
        case node::BreakStatement:
        case node::ContinueStatement:
        case node::NullStatement:
            break;
        case node::AssumeStatement:
            child(n, node.as<node::AssumeStatement>().condition(),
                  TreeSort::Expression, false, "condition");
            prvalue(n, node.as<node::AssumeStatement>().condition(),
                    "condition");
            break;
        case node::GnuAsmStatement:
            list(n, node.as<node::GnuAsmStatement>().operands_first(),
                 node.as<node::GnuAsmStatement>().operands_count(),
                 TreeSort::Expression, "operand");
            break;
        case node::ConditionDeclaration:
            child(n, node.as<node::ConditionDeclaration>().declaration(),
                  TreeSort::Statement, false, "declaration");
            child(n, node.as<node::ConditionDeclaration>().condition(),
                  TreeSort::Expression, false, "value");
            break;
        case node::FunctionBody:
            if (!node.as<node::FunctionBody>().block() ||
                analysis.semantics[node.as<node::FunctionBody>().block()]
                        .kind != node::Block)
                problem(n, "no outermost block");
            else
                walk(node.as<node::FunctionBody>().block());
            child(n, node.as<node::FunctionBody>().member_initializers(),
                  TreeSort::Statement, true, "member initializations");
            child(n, node.as<node::FunctionBody>().destructions(),
                  TreeSort::Statement, true, "subobject destructions");
            child(n, node.as<node::FunctionBody>().handlers(),
                  TreeSort::Statement, true, "function-try-block handlers");
            break;
        }
    }
    /* whether try_statement n is a function_body's d */
    bool function_handlers(SemanticIndex n) const
    {
        const SemanticNode &t = analysis.semantics[n];
        return t.kind == node::TryStatement &&
               !t.as<node::TryStatement>().block();
    }
};

/* the result of each declaration of declarations, by its node */
AnalysisResult declaration_result(const SemanticAnalysis &analysis,
                                  NodeIndex declaration)
{
    for (const AnalysedDeclaration &d : analysis.declarations)
        if (d.node == declaration)
            return d.result;
    return AnalysisResult::Unsupported;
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
        if (analysis.declarations[j].result != AnalysisResult::WellFormed)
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
        if (declaration_result(analysis, d.declaration) !=
            AnalysisResult::WellFormed)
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
    if (node.kind == node::Constant || node.kind == node::CaseLabel)
        print(out, " =", static_cast<unsigned long long>(node.value));
    bool a_is_entity = node.kind == node::Entity ||
                       node.kind == node::MemberPointer ||
                       node.kind == node::DeclarationStatement;
    if (a_is_entity)
        print(out, " entity #", node.entity_a().index());
    common::buffer_string_append(out, "\n");
    /* (0 where a slot holds no node of this kind) */
    for (SemanticIndex child : node.children())
        if (child && analysis.semantics.contains(child))
            dump_node(analysis, tokens, child, depth + 1, out);
    if (node.kind == node::FunctionBody) {
        for (unsigned i = 0; i <= depth; i++)
            common::buffer_string_append(out, "  ");
        common::buffer_string_append(out, "parameters");
        for (uint32_t i = 0;
             i < node.as<node::FunctionBody>().parameters_count(); i++)
            print(out, " #",
                  analysis.semantics.items(
                      node.as<node::FunctionBody>().parameters_first())[i]);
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
