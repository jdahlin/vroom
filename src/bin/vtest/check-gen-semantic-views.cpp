/*
 * vtest --gen semantic-views [--check]: the typed views of the semantic tree's nodes
 * (src/include/frontend/cplusplus/semantic-views.inc, which sema.h includes;
 * src/tools/gen-semantic-views.py before it).  Per node kind a view,
 * SemanticView<SemanticNode::Kind::X>, whose accessors name the fields that kind has, an edit
 * with the setters, and the mask of its fields a to d that hold a child node, for walks over any
 * kind; sema/semantic-kinds.inc says what each field means.
 *
 * A field is "name:slot" with slot one of
 *   a b c d     a child node
 *   #a .. #d    a number kept in that slot, no child
 *   ~a .. ~d    a node kept in that slot, not walked as a child
 *   ?b          a bool kept in that slot
 *   &a &b       an entity
 *   op          the op byte
 *   value       the 64-bit value
 *   type        the computation type (kept in d)
 *   list        first and count (kept in c and d): name_first(), name_count()
 *   vlist       a list kept in value, of a kind that uses c and d
 * and "slot@shift.width" (after #, ? or alone, slot op, value, c) some bits of it.
 */
#include <array>
#include <stdint.h>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct ViewRow {
    const char *kind;
    const char *fields;
};

constexpr std::array<ViewRow, 77> views = {{
    {.kind = "Constant", .fields = "constant:value"},
    {.kind = "StringLiteral", .fields = ""},
    {.kind = "Entity", .fields = "entity:&a forwarded:?op"},
    {.kind = "Conversion",
     .fields = "operand:a base_subobject:&b offset:value"},
    {.kind = "VectorShuffle", .fields = "left:a right:b builtin:op lanes:list"},
    {.kind = "ComplexValue", .fields = "real:a imaginary:b"},
    {.kind = "ComplexPart", .fields = "operand:a part:op"},
    {.kind = "CompoundLiteral", .fields = "initializer:a"},
    {.kind = "Unary", .fields = "operand:a"},
    {.kind = "Address", .fields = "operand:a"},
    {.kind = "Indirection", .fields = "operand:a"},
    {.kind = "Increment", .fields = "operand:a"},
    {.kind = "Binary", .fields = "left:a right:b"},
    {.kind = "LogicalAnd", .fields = "left:a right:b"},
    {.kind = "LogicalOr", .fields = "left:a right:b"},
    {.kind = "Assignment",
     .fields = "left:a right:b initializes:?c@0.1 member_store:?c@1.1 "
               "computation:type"},
    {.kind = "Conditional",
     .fields = "condition:a when_true:b when_false:c omitted_operand:d"},
    {.kind = "Comma", .fields = "left:a right:b"},
    {.kind = "Call",
     .fields = "callee:a object:b virtual_call:?op@0.1 right_first:?op@1.1 "
               "arguments:list"},
    {.kind = "Subscript", .fields = "base:a index:b index_first:?op"},
    {.kind = "Member", .fields = "object:a member:&b accessed_through:#c"},
    {.kind = "BoundMemberFunction",
     .fields = "object:a member:&b accessed_through:#c"},
    {.kind = "MemberPointer", .fields = "member:&a"},
    {.kind = "MemberPointerAccess", .fields = "object:a pointer:b"},
    {.kind = "Zero", .fields = ""},
    {.kind = "InitializerList",
     .fields = "union_member:&a elements:list parenthesized:?op"},
    {.kind = "DefaultMemberInitializer",
     .fields = "initializer:a this_object:&b"},
    {.kind = "BindReference", .fields = "operand:a"},
    {.kind = "Construct",
     .fields = "object:a constructor:&b zeroes_first:?op arguments:list"},
    {.kind = "Destroy", .fields = "object:a destructor:&b virtual_call:?c"},
    {.kind = "NewObject",
     .fields = "allocation:a initialization:b element_count:d deallocation:~c "
               "cookie:value@0.32 may_return_null:?value@63.1"},
    {.kind = "Allocated", .fields = ""},
    {.kind = "ArrayCount", .fields = ""},
    {.kind = "ArraySize", .fields = "elements:a element_size:value cookie:#d"},
    {.kind = "ArrayIndex", .fields = ""},
    {.kind = "DeleteObject",
     .fields =
         "operand:a destruction:b deallocation:c virtual_destructor:value@0.32 "
         "cookie:#value@32.32 allocated:type"},
    {.kind = "ThrowException", .fields = "initialization:a thrown:type"},
    {.kind = "Await", .fields = "declaration:a ready:b suspend:c resume:d"},
    {.kind = "CoroutinePromise", .fields = ""},
    {.kind = "CoroutineHandle", .fields = ""},
    {.kind = "ExceptionObject", .fields = ""},
    {.kind = "VaArg", .fields = "list:a"},
    {.kind = "LabelAddress", .fields = "identifier:value"},
    {.kind = "GnuAsmOperand",
     .fields = "expression:a symbolic_name:#b output:value"},
    {.kind = "SourceLocation", .fields = "builtin:op function:&b"},
    {.kind = "PredefinedName", .fields = "form:op function:&b"},
    {.kind = "DefaultArgument", .fields = "initializer:a function:&b"},
    {.kind = "VtablePointerStore", .fields = "object:a of_class:&b"},
    {.kind = "VariableSize", .fields = "array:type"},
    {.kind = "Block", .fields = "statements:list"},
    {.kind = "ExpressionStatement",
     .fields = "expression:a materializes:?c variant:#d"},
    {.kind = "DeclarationStatement", .fields = "variable:&a initializer:b"},
    {.kind = "Declarations", .fields = "declarations:list"},
    {.kind = "IfStatement",
     .fields = "condition:a substatement:b otherwise:c init:d mode:op "
               "selected:value"},
    {.kind = "WhileStatement", .fields = "condition:a substatement:b"},
    {.kind = "DoStatement", .fields = "substatement:a condition:b"},
    {.kind = "ForStatement",
     .fields = "init:a condition:b step:c substatement:d"},
    {.kind = "ArrayLoop",
     .fields = "substatement:a backwards:?b elements:value"},
    {.kind = "SwitchStatement",
     .fields = "condition:a substatement:b constant_condition:c init:d"},
    {.kind = "CaseLabel", .fields = "substatement:a range_end:b low:value"},
    {.kind = "StatementExpression", .fields = "substatement:a result:b"},
    {.kind = "BlockLiteral", .fields = "closure:a"},
    {.kind = "DefaultLabel", .fields = "substatement:a"},
    {.kind = "IdentifierLabel", .fields = "substatement:a identifier:value"},
    {.kind = "GotoStatement", .fields = "identifier:value written_computed:op"},
    {.kind = "IndirectGotoStatement", .fields = "address:a"},
    {.kind = "BreakStatement", .fields = ""},
    {.kind = "ContinueStatement", .fields = ""},
    {.kind = "ReturnStatement", .fields = "operand:a musttail:op"},
    {.kind = "GnuAsmStatement",
     .fields =
         "operands:list labels_first:#a clobbers_first:#b flags:value@0.32 "
         "outputs:#value@32.16 clobbers_count:#value@48.16"},
    {.kind = "TryStatement", .fields = "block:a handlers:list"},
    {.kind = "Handler", .fields = "declaration:a block:c caught:type"},
    {.kind = "AssumeStatement", .fields = "condition:a"},
    {.kind = "CoroutineReturn", .fields = "expression:a"},
    {.kind = "NullStatement", .fields = ""},
    {.kind = "ConditionDeclaration", .fields = "declaration:a condition:b"},
    {.kind = "FunctionBody",
     .fields = "block:a member_initializers:b destructions:c handlers:d "
               "parameters:vlist"},
}};

struct Bits {
    bool present = false;
    char prefix = 0; /* '#', '?' or 0 */
    char *member = nullptr;
    unsigned shift = 0, width = 0;
};

/* a "[#?]slot@shift.width" */
Bits bits_of(const char *slot)
{
    Bits b;
    const char *p = slot;
    if (*p == '#' || *p == '?')
        b.prefix = *p++;
    char *name = nullptr;
    size_t n = 0;
    if (!strncmp(p, "op@", 3)) {
        name = vtest_suite::text_dup("n.op");
        n = 2;
    } else if (!strncmp(p, "value@", 6)) {
        name = vtest_suite::text_dup("n.value");
        n = 5;
    } else if (p[0] >= 'a' && p[0] <= 'd' && p[1] == '@') {
        name = vtest_suite::text_format("n.%c", p[0]);
        n = 1;
    }
    if (!name)
        return b;
    p += n + 1;
    if (*p < '0' || *p > '9')
        return b;
    char *end = nullptr;
    b.shift = static_cast<unsigned>(strtoul(p, &end, 10));
    if (*end != '.' || end[1] < '0' || end[1] > '9')
        return b;
    b.width = static_cast<unsigned>(strtoul(end + 1, &end, 10));
    if (*end)
        return b;
    b.member = name;
    b.present = true;
    return b;
}

bool is_one_of(const char *slot, char low, char high)
{
    return slot[0] >= low && slot[0] <= high && !slot[1];
}

void print_accessor(Context &out, const char *type, const char *name,
                    const char *expression)
{
    out.print("    %s %s() const", type, name);
    out.print("    {");
    out.print("        return %s;", expression);
    out.print("    }");
}

void accessors(Context &out, const char *name, const char *slot)
{
    if (!strcmp(slot, "list")) {
        print_accessor(out, "uint32_t",
                       vtest_suite::text_format("%s_first", name), "n.c");
        print_accessor(out, "uint32_t",
                       vtest_suite::text_format("%s_count", name), "n.d");
        return;
    }
    if (!strcmp(slot, "vlist")) {
        print_accessor(out, "uint32_t",
                       vtest_suite::text_format("%s_first", name),
                       "static_cast<uint32_t>(n.value)");
        print_accessor(out, "uint32_t",
                       vtest_suite::text_format("%s_count", name),
                       "static_cast<uint32_t>(n.value >> 32)");
        return;
    }
    Bits b = bits_of(slot);
    if (b.present) {
        char *read = vtest_suite::text_format(
            "((%s >> %u) & 0x%llxu)", b.member, b.shift, (1ull << b.width) - 1);
        if (b.prefix == '?') {
            print_accessor(out, "bool", name,
                           vtest_suite::text_format("%s != 0", read));
            return;
        }
        if (!strcmp(b.member, "n.value") || !strcmp(b.member, "n.op"))
            read = vtest_suite::text_format("static_cast<uint32_t>%s", read);
        print_accessor(out, "uint32_t", name, read);
        return;
    }
    if (!strcmp(slot, "op"))
        print_accessor(out, "uint8_t", name, "n.op");
    else if (!strcmp(slot, "value"))
        print_accessor(out, "uint64_t", name, "n.value");
    else if (!strcmp(slot, "type"))
        print_accessor(out, "QualifiedType", name, "QualifiedType{n.d}");
    else if (slot[0] == '&')
        print_accessor(out, "EntityIndex", name,
                       vtest_suite::text_format("n.entity_%c()", slot[1]));
    else if (slot[0] == '?')
        print_accessor(out, "bool", name,
                       vtest_suite::text_format("n.%s != 0", slot + 1));
    else if (slot[0] == '#')
        print_accessor(
            out, "uint32_t", name,
            vtest_suite::text_format("n.%c", slot[strlen(slot) - 1]));
    else
        print_accessor(out, "SemanticIndex", name,
                       vtest_suite::text_format("SemanticIndex(n.%c)",
                                                slot[strlen(slot) - 1]));
}

void print_setter(Context &out, const char *name, const char *parameters,
                  const char *first, const char *second)
{
    out.print("    void set_%s(%s) const", name, parameters);
    out.print("    {");
    out.print("        %s", first);
    if (second)
        out.print("        %s", second);
    out.print("    }");
}

void setters(Context &out, const char *name, const char *slot)
{
    if (!strcmp(slot, "list")) {
        print_setter(out, name, "uint32_t first, uint32_t count",
                     "n.c = first;", "n.d = count;");
        return;
    }
    if (!strcmp(slot, "vlist")) {
        print_setter(out, name, "uint32_t first, uint32_t count",
                     "n.value = static_cast<uint64_t>(count) << 32 | first;",
                     nullptr);
        return;
    }
    Bits b = bits_of(slot);
    if (b.present) {
        uint64_t mask = (1ull << b.width) - 1;
        const char *type = "uint32_t";
        if (b.prefix == '?')
            type = "bool";
        const char *stored = "uint32_t";
        if (!strcmp(b.member, "n.value"))
            stored = "uint64_t";
        else if (!strcmp(b.member, "n.op"))
            stored = "uint8_t";
        const char *value = "v";
        char *cast = vtest_suite::text_format("static_cast<%s>(v)", stored);
        if (b.prefix == '?' || strcmp(stored, "uint32_t"))
            value = cast;
        char *clear = vtest_suite::text_format(
            "%lluu", static_cast<unsigned long long>(mask << b.shift));
        if (strcmp(stored, "uint32_t"))
            clear = vtest_suite::text_format(
                "static_cast<%s>(0x%llxu) << %u", stored,
                static_cast<unsigned long long>(mask), b.shift);
        char *merged = vtest_suite::text_format(
            "kept | (%s & 0x%llxu) << %u", value,
            static_cast<unsigned long long>(mask), b.shift);
        if (!strcmp(stored, "uint8_t"))
            merged =
                vtest_suite::text_format("static_cast<%s>(%s)", stored, merged);
        print_setter(out, name, vtest_suite::text_format("%s v", type),
                     vtest_suite::text_format("%s kept = %s & ~(%s);", stored,
                                              b.member, clear),
                     vtest_suite::text_format("%s = %s;", b.member, merged));
        return;
    }
    if (!strcmp(slot, "op"))
        print_setter(out, name, "uint8_t v", "n.op = v;", nullptr);
    else if (!strcmp(slot, "value"))
        print_setter(out, name, "uint64_t v", "n.value = v;", nullptr);
    else if (!strcmp(slot, "type"))
        print_setter(out, name, "QualifiedType v", "n.d = v.bits;", nullptr);
    else if (slot[0] == '&')
        print_setter(out, name, "EntityIndex v",
                     vtest_suite::text_format("n.set_entity_%c(v);", slot[1]),
                     nullptr);
    else if (slot[0] == '?')
        print_setter(out, name, "bool v",
                     vtest_suite::text_format("n.%s = v;", slot + 1), nullptr);
    else if (slot[0] == '#')
        print_setter(
            out, name, "uint32_t v",
            vtest_suite::text_format("n.%c = v;", slot[strlen(slot) - 1]),
            nullptr);
    else
        print_setter(out, name, "SemanticIndex v",
                     vtest_suite::text_format("n.%c = v.index();",
                                              slot[strlen(slot) - 1]),
                     nullptr);
}

/* the fields of a row, each split at its colon: calls EACH(name, slot) */
struct Field {
    char *name = nullptr;
    char *slot = nullptr;
};

void split_fields(const char *fields, Array<Field> *out)
{
    char *copy = vtest_suite::text_dup(fields);
    for (char *rest = copy, *word = nullptr; (word = strsep(&rest, " "));) {
        if (!*word)
            continue;
        char *colon = strchr(word, ':');
        if (!colon)
            continue;
        *colon = 0;
        Field &f = out->add();
        f.name = word;
        f.slot = colon + 1;
    }
}

int child_mask(const Array<Field> &fields)
{
    int mask = 0;
    for (int i = 0; i < fields.n; i++) {
        const char *slot = fields.v[i].slot;
        if (is_one_of(slot, 'a', 'd'))
            mask |= 1 << (slot[0] - 'a');
    }
    return mask;
}

int list_place(const Array<Field> &fields)
{
    for (int i = 0; i < fields.n; i++) {
        if (!strcmp(fields.v[i].slot, "list"))
            return 1;
        if (!strcmp(fields.v[i].slot, "vlist"))
            return 2;
    }
    return 0;
}

const char *row_fields(const char *kind)
{
    const char *found = nullptr;
    for (const ViewRow &row : views)
        if (!strcmp(row.kind, kind))
            found = row.fields;
    return found;
}

void print_view_class(Context &out, const char *kind, const char *what,
                      const char *param, const char *member)
{
    out.print("template <> class Semantic%s<SemanticNode::Kind::%s>", what,
              kind);
    out.print("{");
    out.print("  public:");
    out.print("    explicit Semantic%s(%sSemanticNode &node) : n(node)", what,
              param);
    out.print("    {");
    out.print("    }");
    (void)member;
}

int run_semantic_views(Context &c)
{
    char *kinds_text_path =
        c.path("src/frontend/cplusplus/sema/semantic-kinds.inc");
    size_t length = 0;
    char *text = vtest_suite::file_text(kinds_text_path, &length);
    if (!text) {
        c.print("gen-semantic-views: cannot read %s", kinds_text_path);
        return 2;
    }
    Array<char *> kinds;
    for (size_t i = 0; i < length;) {
        size_t end = i;
        while (end < length && text[end] != '\n')
            end++;
        static constexpr const char *marker = "SEMANTIC_KIND(";
        if (end - i > 14 && !strncmp(text + i, marker, 14)) {
            size_t k = i + 14;
            size_t w = k;
            while (w < end && is_word(text[w]))
                w++;
            if (w > k && w < end && text[w] == ',')
                kinds.add() = vtest_suite::text_format(
                    "%.*s", static_cast<int>(w - k), text + k);
        }
        i = end + 1;
    }
    for (const ViewRow &row : views) {
        bool known = false;
        for (int i = 0; i < kinds.n; i++)
            known = known || !strcmp(kinds[i], row.kind);
        if (!known) {
            c.print("gen-semantic-views: no such kind: %s", row.kind);
            return 1;
        }
    }
    Context out;
    out.print("/* Generated by vtest --gen semantic-views: do not edit. */");
    out.print("");
    for (int i = 0; i < kinds.n; i++) {
        const char *fields = row_fields(kinds[i]);
        if (!fields)
            continue;
        Array<Field> list;
        split_fields(fields, &list);
        print_view_class(out, kinds[i], "View", "const ", nullptr);
        for (int k = 0; k < list.n; k++)
            accessors(out, list.v[k].name, list.v[k].slot);
        out.print("");
        out.print("  private:");
        out.print("    [[maybe_unused]] const SemanticNode &n;");
        out.print("};");
        out.print("");
        print_view_class(out, kinds[i], "Edit", "", nullptr);
        for (int k = 0; k < list.n; k++)
            setters(out, list.v[k].name, list.v[k].slot);
        out.print("");
        out.print("  private:");
        out.print("    [[maybe_unused]] SemanticNode &n;");
        out.print("};");
        out.print("");
    }
    out.print(
        "/* per kind with a view: bit 0 to 3, its a to d is a child node */");
    out.print(
        "inline constexpr std::array<uint8_t, %d> semantic_child_mask = {",
        kinds.n);
    for (int i = 0; i < kinds.n; i++) {
        Array<Field> list;
        const char *fields = row_fields(kinds[i]);
        if (fields)
            split_fields(fields, &list);
        out.print("    %d, /* %s */", child_mask(list), kinds[i]);
    }
    out.print("};");
    out.print("");
    out.print(
        "/* where a kind keeps its list: 0 none, 1 in c and d, 2 in value */");
    out.print(
        "inline constexpr std::array<uint8_t, %d> semantic_list_place = {",
        kinds.n);
    for (int i = 0; i < kinds.n; i++) {
        Array<Field> list;
        const char *fields = row_fields(kinds[i]);
        if (fields)
            split_fields(fields, &list);
        out.print("    %d, /* %s */", list_place(list), kinds[i]);
    }
    out.print("};");
    char *target = c.path("src/include/frontend/cplusplus/semantic-views.inc");
    if (c.check) {
        size_t current_length = 0;
        char *current = vtest_suite::file_text(target, &current_length);
        if (!current || current_length != out.out_size ||
            memcmp(current, out.out, current_length)) {
            c.print("gen-semantic-views: %s is not current", target);
            return 1;
        }
        return 0;
    }
    FILE *f = fopen(target, "w");
    if (!f)
        return 2;
    fwrite(out.out, 1, out.out_size, f);
    fclose(f);
    return 0;
}

Check gen_semantic_views = {
    .name = "gen-semantic-views",
    .about = "semantic-views.inc: the typed views of the semantic tree",
    .run = run_semantic_views,
    .in_all = false};
CheckRegistration gen_semantic_views_registration(&gen_semantic_views);

} // namespace

} // namespace vtest_check
