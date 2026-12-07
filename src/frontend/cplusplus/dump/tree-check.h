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

    void problem(uint32_t n, const char *what)
    {
        const SemanticNode &node = analysis.semantics[n];
        SourcePosition at = tokens.position(node.at);
        common::buffer_format_append(out, "tree %s:%u:%u: %s: %s\n",
                                     at.file_name, at.line, at.column,
                                     semantic_kind_name(node.kind), what);
        problems++;
    }

    static bool is_expression(SemanticNode::Kind k)
    {
        return (k >= SemanticNode::Kind::Constant &&
                k <= SemanticNode::Kind::MemberPointerAccess) ||
               k == SemanticNode::Kind::ConditionDeclaration ||
               /* [ext:gnu_statement_expressions] ({ ... }) */
               k == SemanticNode::Kind::StatementExpression ||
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
       ([dcl.init.ref]/5.4: held in a temporary) (class_object) */
    bool class_object(uint32_t c) const
    {
        const SemanticNode &node = analysis.semantics[c];
        if (node.kind != SemanticNode::Kind::InitializerList)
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
    void child(uint32_t parent, uint32_t c, TreeSort sort, bool optional,
               const char *what)
    {
        if (!c) {
            if (!optional) {
                char message[64];
                snprintf(message, sizeof message, "no %s", what);
                problem(parent, message);
            }
            return;
        }
        if (c >= analysis.semantics.size()) {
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

    void prvalue(uint32_t parent, uint32_t c, const char *what)
    {
        if (!c || c >= analysis.semantics.size())
            return;
        if (analysis.semantics[c].category != ValueCategory::Prvalue) {
            char message[64];
            snprintf(message, sizeof message, "the %s is not a prvalue", what);
            problem(parent, message);
        }
    }

    void condition(uint32_t parent, uint32_t c)
    {
        if (!c || c >= analysis.semantics.size())
            return;
        prvalue(parent, c, "condition");
        if (!is_bool(analysis.semantics[c].type))
            problem(parent, "the condition is not a bool");
    }

    void list(uint32_t parent, TreeSort sort, const char *what)
    {
        const SemanticNode &node = analysis.semantics[parent];
        CheckedSpan<const uint32_t> items =
            analysis.semantics.items(node.first);
        for (uint32_t i = 0; i < node.count; i++)
            child(parent, items[i], sort, false, what);
    }

    void walk(uint32_t n)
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
            child(n, node.a, TreeSort::Statement, false, "block");
            child(n, node.b, TreeSort::Expression, true, "result");
            break;
        case SemanticNode::Kind::ComplexValue:
            child(n, node.a, TreeSort::Expression, false, "real");
            child(n, node.b, TreeSort::Expression, false, "imag");
            break;
        case SemanticNode::Kind::ComplexPart:
            child(n, node.a, TreeSort::Expression, false, "operand");
            break;
        case SemanticNode::Kind::Entity:
            if (!node.a)
                problem(n, "no entity");
            break;
        case SemanticNode::Kind::Conversion: {
            /* (a discarded int{} is its zero) */
            TreeSort operand = TreeSort::Expression;
            if (node.op == static_cast<uint8_t>(ConversionKind::ToVoid))
                operand = TreeSort::Initializer;
            child(n, node.a, operand, false, "operand");
            if (node.category != ValueCategory::Prvalue)
                problem(n, "a conversion's value is not a prvalue");
            if (node.op ==
                    static_cast<uint8_t>(ConversionKind::LvalueToRvalue) &&
                node.a &&
                analysis.semantics[node.a].category == ValueCategory::Prvalue)
                problem(n, "the operand of an lvalue-to-rvalue conversion is "
                           "a prvalue");
            if ((node.op ==
                     static_cast<uint8_t>(ConversionKind::DerivedToBase) ||
                 node.op ==
                     static_cast<uint8_t>(ConversionKind::BaseToDerived)) &&
                (!node.b ||
                 !analysis.entity_table[node.entity_b()].base_subobject))
                problem(n, "no base subobject");
            /* the conversions of a glvalue, and the discarding of any
               value ([expr.static.cast]/6); [ext:clang_bit_cast] an array
               operand is its object */
            bool array_bit_cast =
                node.op == static_cast<uint8_t>(ConversionKind::BitCast) &&
                node.a && node.a < analysis.semantics.size() &&
                analysis.type_table[analysis.semantics[node.a]
                                        .type.unqualified()]
                        .kind == Type::Kind::Array;
            if (!array_bit_cast &&
                node.op !=
                    static_cast<uint8_t>(ConversionKind::LvalueToRvalue) &&
                node.op !=
                    static_cast<uint8_t>(ConversionKind::ArrayToPointer) &&
                node.op !=
                    static_cast<uint8_t>(ConversionKind::FunctionToPointer) &&
                node.op != static_cast<uint8_t>(ConversionKind::ToVoid))
                prvalue(n, node.a, "operand");
            break;
        }
        case SemanticNode::Kind::Unary:
            child(n, node.a, TreeSort::Expression, false, "operand");
            prvalue(n, node.a, "operand");
            break;
        case SemanticNode::Kind::Address:
        case SemanticNode::Kind::Increment:
            child(n, node.a, TreeSort::Expression, false, "operand");
            break;
        case SemanticNode::Kind::Indirection:
            child(n, node.a, TreeSort::Expression, false, "operand");
            prvalue(n, node.a, "operand");
            break;
        case SemanticNode::Kind::Binary:
            child(n, node.a, TreeSort::Expression, false, "left operand");
            child(n, node.b, TreeSort::Expression, false, "right operand");
            prvalue(n, node.a, "left operand");
            prvalue(n, node.b, "right operand");
            break;
        case SemanticNode::Kind::Subscript:
            child(n, node.a, TreeSort::Expression, false, "left operand");
            child(n, node.b, TreeSort::Expression, false, "right operand");
            /* [ext:gnu_vector_size]: a lane of a vector object is an lvalue
               of that object, which the vector operand is */
            if (node.a >= analysis.semantics.size() ||
                !is_vector_kind(analysis
                                    .type_table[analysis.semantics[node.a]
                                                    .type.unqualified()]
                                    .kind))
                prvalue(n, node.a, "left operand");
            prvalue(n, node.b, "right operand");
            break;
        case SemanticNode::Kind::LogicalAnd:
        case SemanticNode::Kind::LogicalOr:
            child(n, node.a, TreeSort::Expression, false, "left operand");
            child(n, node.b, TreeSort::Expression, false, "right operand");
            condition(n, node.a);
            condition(n, node.b);
            break;
        case SemanticNode::Kind::Assignment:
            child(n, node.a, TreeSort::Expression, false, "left operand");
            {
                /* a member's initialization (c) may be a zero: a() */
                TreeSort stored = TreeSort::Expression;
                if (node.c)
                    stored = TreeSort::Initializer;
                child(n, node.b, stored, false, "right operand");
            }
            if (node.a &&
                analysis.semantics[node.a].category != ValueCategory::Lvalue)
                problem(n, "the left operand is not an lvalue");
            prvalue(n, node.b, "right operand");
            break;
        case SemanticNode::Kind::Conditional:
            child(n, node.a, TreeSort::Expression, false, "condition");
            child(n, node.b, TreeSort::Expression, !!node.d, "second operand");
            /* [ext:gnu_conditional_omitted] its value */
            child(n, node.d, TreeSort::Expression, !!node.b, "first operand");
            child(n, node.c, TreeSort::Expression, false, "third operand");
            condition(n, node.a);
            break;
        case SemanticNode::Kind::Comma:
            child(n, node.a, TreeSort::Expression, false, "left operand");
            child(n, node.b, TreeSort::Expression, false, "right operand");
            break;
        case SemanticNode::Kind::Call:
            child(n, node.a, TreeSort::Expression, false, "function");
            child(n, node.b, TreeSort::Expression, true, "object address");
            if (node.b)
                prvalue(n, node.b, "object address");
            list(n, TreeSort::Initializer, "argument");
            break;
        case SemanticNode::Kind::Member:
            child(n, node.a, TreeSort::Expression, false, "object");
            if (!node.b)
                problem(n, "no member");
            break;
        case SemanticNode::Kind::MemberPointer:
            if (!node.a ||
                !analysis.entity_table[node.entity_a()].nonstatic_member)
                problem(n, "no non-static member");
            break;
        case SemanticNode::Kind::MemberPointerAccess:
            child(n, node.a, TreeSort::Expression, false, "object address");
            prvalue(n, node.a, "object address");
            child(n, node.b, TreeSort::Expression, false, "pointer to member");
            prvalue(n, node.b, "pointer to member");
            break;
        case SemanticNode::Kind::BoundMemberFunction:
            /* only a call's function, which the call replaces */
            problem(n, "a bound member function outside a call");
            break;
        case SemanticNode::Kind::CompoundLiteral:
            child(n, node.a, TreeSort::Initializer, false, "initializer");
            break;
        case SemanticNode::Kind::VectorShuffle:
            child(n, node.a, TreeSort::Expression, false, "first vector");
            child(n, node.b, TreeSort::Expression, false, "second vector");
            list(n, TreeSort::Expression, "index");
            break;
        case SemanticNode::Kind::InitializerList:
            list(n, TreeSort::Initializer, "element");
            break;
        case SemanticNode::Kind::DefaultMemberInitializer:
            child(n, node.a, TreeSort::Initializer, false, "initializer");
            break;
        case SemanticNode::Kind::BindReference:
            /* a reference initialized from {}: the temporary is the value
               initialization of its type, a zero ([dcl.init.list]/3.10,
               /3.11) */
            if (node.a &&
                analysis.semantics[node.a].kind == SemanticNode::Kind::Zero)
                break;
            child(n, node.a, TreeSort::Expression, false, "referent");
            break;
        case SemanticNode::Kind::Construct:
            child(n, node.a, TreeSort::Expression, true, "object");
            if (!node.b || analysis.entity_table[node.entity_b()].special !=
                               Entity::SpecialMember::Constructor)
                problem(n, "no constructor");
            list(n, TreeSort::Initializer, "argument");
            break;
        case SemanticNode::Kind::VaArg:
            child(n, node.a, TreeSort::Expression, false, "va_list");
            break;
        case SemanticNode::Kind::GnuAsmOperand:
            child(n, node.a, TreeSort::Expression, false, "expression");
            if (node.value && node.a && node.a < analysis.semantics.size() &&
                analysis.semantics[node.a].category != ValueCategory::Lvalue)
                problem(n, "an asm output is not an lvalue");
            break;
        case SemanticNode::Kind::SourceLocation:
        case SemanticNode::Kind::PredefinedName:
        case SemanticNode::Kind::LabelAddress:
        case SemanticNode::Kind::VariableSize:
            break;
        case SemanticNode::Kind::DefaultArgument:
            child(n, node.a, TreeSort::Initializer, false, "argument");
            break;
        case SemanticNode::Kind::VtablePointerStore:
            child(n, node.a, TreeSort::Expression, false, "object address");
            prvalue(n, node.a, "object address");
            if (!node.b ||
                !analysis.entity_table[node.entity_b()].details().dynamic)
                problem(n, "no dynamic class");
            break;
        case SemanticNode::Kind::Destroy:
            child(n, node.a, TreeSort::Expression, false, "object");
            if (!node.b || analysis.entity_table[node.entity_b()].special !=
                               Entity::SpecialMember::Destructor)
                problem(n, "no destructor");
            break;
        case SemanticNode::Kind::NewObject:
            child(n, node.a, TreeSort::Expression, false, "allocation");
            child(n, node.b, TreeSort::Initializer, true, "initialization");
            child(n, node.d, TreeSort::Expression, true, "count");
            child(n, node.first, TreeSort::Expression, true, "deallocation");
            prvalue(n, node.a, "allocation");
            break;
        case SemanticNode::Kind::Allocated:
        case SemanticNode::Kind::ArrayCount:
        case SemanticNode::Kind::ArrayIndex:
            break;
        case SemanticNode::Kind::ArraySize:
            child(n, node.a, TreeSort::Expression, false, "count");
            prvalue(n, node.a, "count");
            break;
        case SemanticNode::Kind::DeleteObject:
            child(n, node.a, TreeSort::Expression, false, "operand");
            child(n, node.b, TreeSort::Initializer, true, "destruction");
            child(n, node.c, TreeSort::Expression, false, "deallocation");
            prvalue(n, node.a, "operand");
            break;
        case SemanticNode::Kind::ThrowException:
            child(n, node.a, TreeSort::Initializer, true, "initialization");
            break;
        case SemanticNode::Kind::ExceptionObject:
            break;
        case SemanticNode::Kind::TryStatement:
            /* (a function-try-block's: the function_body's a) */
            child(n, node.a, TreeSort::Statement, function_handlers(n),
                  "compound-statement");
            list(n, TreeSort::Statement, "handler");
            break;
        case SemanticNode::Kind::Handler:
            child(n, node.a, TreeSort::Statement, true, "declaration");
            child(n, node.c, TreeSort::Statement, false, "compound-statement");
            break;
        case SemanticNode::Kind::Block:
        case SemanticNode::Kind::Declarations:
            list(n, TreeSort::Statement, "statement");
            break;
        case SemanticNode::Kind::ExpressionStatement:
            /* a destructor's call of a subobject's destructor
               ([class.dtor]/13) is a statement of its own */
            if (node.a && node.a < analysis.semantics.size() &&
                analysis.semantics[node.a].kind == SemanticNode::Kind::Destroy)
                child(n, node.a, TreeSort::Initializer, false, "expression");
            else
                child(n, node.a, TreeSort::Expression, false, "expression");
            break;
        case SemanticNode::Kind::DeclarationStatement:
            if (!node.a)
                problem(n, "no variable");
            child(n, node.b, TreeSort::Initializer, true, "initializer");
            break;
        case SemanticNode::Kind::IfStatement:
            child(n, node.d, TreeSort::Statement, true, "init-statement");
            /* (op 2: if consteval, no condition, either substatement may
               be absent) */
            if (node.op != 2) {
                child(n, node.a, TreeSort::Expression, false, "condition");
                condition(n, node.a);
            }
            child(n, node.b, TreeSort::Statement, node.op == 2, "substatement");
            child(n, node.c, TreeSort::Statement, true, "else");
            break;
        case SemanticNode::Kind::WhileStatement:
            child(n, node.a, TreeSort::Expression, false, "condition");
            condition(n, node.a);
            child(n, node.b, TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::DoStatement:
            child(n, node.a, TreeSort::Statement, false, "substatement");
            child(n, node.b, TreeSort::Expression, false, "condition");
            condition(n, node.b);
            break;
        case SemanticNode::Kind::ArrayLoop:
            child(n, node.a, TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::ForStatement:
            /* none in the loop [stmt.ranged]/1 expands to: its declarations
               precede it in a block */
            child(n, node.a, TreeSort::Statement, true, "init-statement");
            child(n, node.b, TreeSort::Expression, true, "condition");
            condition(n, node.b);
            child(n, node.c, TreeSort::Expression, true, "expression");
            child(n, node.d, TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::SwitchStatement:
            child(n, node.d, TreeSort::Statement, true, "init-statement");
            child(n, node.a, TreeSort::Expression, false, "condition");
            prvalue(n, node.a, "condition");
            child(n, node.b, TreeSort::Statement, false, "substatement");
            break;
        case SemanticNode::Kind::CaseLabel:
        case SemanticNode::Kind::DefaultLabel:
        case SemanticNode::Kind::IdentifierLabel:
            child(n, node.a, TreeSort::Statement, false, "statement");
            break;
        case SemanticNode::Kind::ReturnStatement:
            child(n, node.a, TreeSort::Initializer, true, "operand");
            break;
        case SemanticNode::Kind::IndirectGotoStatement:
            child(n, node.a, TreeSort::Expression, false, "address");
            prvalue(n, node.a, "address");
            break;
        case SemanticNode::Kind::GotoStatement:
        case SemanticNode::Kind::BreakStatement:
        case SemanticNode::Kind::ContinueStatement:
        case SemanticNode::Kind::NullStatement:
            break;
        case SemanticNode::Kind::AssumeStatement:
            child(n, node.a, TreeSort::Expression, false, "condition");
            prvalue(n, node.a, "condition");
            break;
        case SemanticNode::Kind::GnuAsmStatement:
            list(n, TreeSort::Expression, "operand");
            break;
        case SemanticNode::Kind::ConditionDeclaration:
            child(n, node.a, TreeSort::Statement, false, "declaration");
            child(n, node.b, TreeSort::Expression, false, "value");
            break;
        case SemanticNode::Kind::FunctionBody:
            if (!node.a ||
                analysis.semantics[node.a].kind != SemanticNode::Kind::Block)
                problem(n, "no outermost block");
            else
                walk(node.a);
            child(n, node.b, TreeSort::Statement, true,
                  "member initializations");
            child(n, node.c, TreeSort::Statement, true,
                  "subobject destructions");
            child(n, node.d, TreeSort::Statement, true,
                  "function-try-block handlers");
            break;
        }
    }
    /* whether try_statement n is a function_body's d */
    bool function_handlers(uint32_t n) const
    {
        const SemanticNode &t = analysis.semantics[n];
        return t.kind == SemanticNode::Kind::TryStatement && !t.a;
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
        uint32_t n = x.meaning.node;
        if (!n) {
            TokenIndex at = x.at.token();
            if (!x.at.is_token())
                at = tree[x.at.index()].first_token;
            SourcePosition p = tokens.position(at);
            common::buffer_format_append(out,
                                         "tree %s:%u:%u: an expression without "
                                         "a node\n",
                                         p.file_name, p.line, p.column);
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
        uint32_t root = analysis.entity_table[d.entity].definition;
        if (!root) {
            SourcePosition p = tokens.position(tree[d.declaration].first_token);
            common::buffer_format_append(out,
                                         "tree %s:%u:%u: a definition without "
                                         "a tree\n",
                                         p.file_name, p.line, p.column);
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
               uint32_t n, unsigned depth, common::Buffer *out)
{
    const SemanticNode &node = analysis.semantics[n];
    for (unsigned i = 0; i < depth; i++)
        common::buffer_string_append(out, "  ");
    SourcePosition at = tokens.position(node.at);
    common::buffer_format_append(out, "%s", semantic_kind_name(node.kind));
    if (node.op)
        common::buffer_format_append(out, "/%u", node.op);
    common::buffer_format_append(out, " %u:%u", at.line, at.column);
    bool expression = TreeChecker::is_initializer(node.kind);
    if (expression) {
        common::buffer_string_append(out, " ");
        if (!write_expression_claim(analysis.type_table, node.type,
                                    node.category, out))
            common::buffer_string_append(out, "?");
    }
    if (node.kind == SemanticNode::Kind::Constant ||
        node.kind == SemanticNode::Kind::CaseLabel)
        common::buffer_format_append(
            out, " =%llu", static_cast<unsigned long long>(node.value));
    bool a_is_entity = node.kind == SemanticNode::Kind::Entity ||
                       node.kind == SemanticNode::Kind::MemberPointer ||
                       node.kind == SemanticNode::Kind::DeclarationStatement;
    if (a_is_entity)
        common::buffer_format_append(out, " entity #%u", node.a);
    common::buffer_string_append(out, "\n");
    uint32_t children[4] = {node.a, node.b, node.c, node.d};
    /* a member's and a constructor call's b is an entity */
    if (node.kind == SemanticNode::Kind::Member ||
        node.kind == SemanticNode::Kind::Construct)
        children[1] = 0;
    for (unsigned i = 0; i < 4; i++) {
        if (i == 0 && a_is_entity)
            continue;
        if (children[i] && children[i] < analysis.semantics.size())
            dump_node(analysis, tokens, children[i], depth + 1, out);
    }
    if (node.kind == SemanticNode::Kind::FunctionBody) {
        for (unsigned i = 0; i <= depth; i++)
            common::buffer_string_append(out, "  ");
        common::buffer_string_append(out, "parameters");
        for (uint32_t i = 0; i < node.count; i++)
            common::buffer_format_append(
                out, " #%u", analysis.semantics.items(node.first)[i]);
        common::buffer_string_append(out, "\n");
        return;
    }
    for (uint32_t i = 0; i < node.count; i++)
        dump_node(analysis, tokens, analysis.semantics.items(node.first)[i],
                  depth + 1, out);
}

void dump_tree(const SemanticAnalysis &analysis, TokenStream &tokens,
               common::Buffer *out)
{
    for (const SemanticAnalysis::DefinitionRecord &d : analysis.definitions) {
        uint32_t root = analysis.entity_table[d.entity].definition;
        common::buffer_format_append(out, "definition of entity #%u\n",
                                     d.entity.index());
        if (root)
            dump_node(analysis, tokens, root, 1, out);
    }
}

} // namespace

#endif
