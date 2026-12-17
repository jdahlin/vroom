/* Microsoft x64 C++ external names (doc/SPEC-msvc-mangling.md).
 * [msvc.name] [msvc.fundamental] [msvc.named] [msvc.cv] [msvc.function]
 * [msvc.object] [msvc.special]: unsupported productions are refused.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include <string.h>

namespace cplusplus
{

/* [msvc.fundamental] */
static const char *microsoft_fundamental(FundamentalType t)
{
    switch (t) {
    case FundamentalType::Void:
        return "X";
    case FundamentalType::Bool:
        return "_N";
    case FundamentalType::Char:
        return "D";
    case FundamentalType::SignedChar:
        return "C";
    case FundamentalType::UnsignedChar:
        return "E";
    case FundamentalType::ShortInt:
        return "F";
    case FundamentalType::UnsignedShortInt:
        return "G";
    case FundamentalType::Int:
        return "H";
    case FundamentalType::UnsignedInt:
        return "I";
    case FundamentalType::LongInt:
        return "J";
    case FundamentalType::UnsignedLongInt:
        return "K";
    case FundamentalType::LongLongInt:
        return "_J";
    case FundamentalType::UnsignedLongLongInt:
        return "_K";
    case FundamentalType::Float:
        return "M";
    case FundamentalType::Double:
        return "N";
    case FundamentalType::LongDouble:
        return "O";
    case FundamentalType::WcharT:
        return "_W";
    case FundamentalType::Char16T:
        return "_S";
    case FundamentalType::Char32T:
        return "_U";
    default:
        return "";
    }
}

/* [msvc.special] Operator codes measured against MSVC x64. Unary and binary operators
   sharing a token share the same name; their signatures distinguish them. */
static const char *microsoft_operator(const Entity &x)
{
    switch (x.details().implemented) {
    case PreprocessingOpOrPunc::LeftBracket:
        return "?A";
    case PreprocessingOpOrPunc::LeftParenthesis:
        return "?R";
    case PreprocessingOpOrPunc::Plus:
        return "?H";
    case PreprocessingOpOrPunc::Minus:
        return "?G";
    case PreprocessingOpOrPunc::Star:
        return "?D";
    case PreprocessingOpOrPunc::Slash:
        return "?K";
    case PreprocessingOpOrPunc::Percent:
        return "?L";
    case PreprocessingOpOrPunc::Ampersand:
        return "?I";
    case PreprocessingOpOrPunc::Bar:
        return "?U";
    case PreprocessingOpOrPunc::Caret:
        return "?T";
    case PreprocessingOpOrPunc::Tilde:
        return "?S";
    case PreprocessingOpOrPunc::Exclamation:
        return "?7";
    case PreprocessingOpOrPunc::EqualEqual:
        return "?8";
    case PreprocessingOpOrPunc::ExclamationEqual:
        return "?9";
    case PreprocessingOpOrPunc::Less:
        return "?M";
    case PreprocessingOpOrPunc::Greater:
        return "?O";
    case PreprocessingOpOrPunc::LessEqual:
        return "?N";
    case PreprocessingOpOrPunc::GreaterEqual:
        return "?P";
    case PreprocessingOpOrPunc::LessLess:
        return "?6";
    case PreprocessingOpOrPunc::GreaterGreater:
        return "?5";
    case PreprocessingOpOrPunc::Comma:
        return "?Q";
    case PreprocessingOpOrPunc::PlusPlus:
        return "?E";
    case PreprocessingOpOrPunc::MinusMinus:
        return "?F";
    case PreprocessingOpOrPunc::PlusEqual:
        return "?Y";
    case PreprocessingOpOrPunc::MinusEqual:
        return "?Z";
    case PreprocessingOpOrPunc::StarEqual:
        return "?X";
    case PreprocessingOpOrPunc::SlashEqual:
        return "?_0";
    case PreprocessingOpOrPunc::PercentEqual:
        return "?_1";
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        return "?_2";
    case PreprocessingOpOrPunc::LessLessEqual:
        return "?_3";
    case PreprocessingOpOrPunc::AmpersandEqual:
        return "?_4";
    case PreprocessingOpOrPunc::BarEqual:
        return "?_5";
    case PreprocessingOpOrPunc::CaretEqual:
        return "?_6";
    default:
        return "";
    }
}

/* [msvc.name] Microsoft names share a ten-entry identifier back-reference table across
   the symbol name and its types. */
struct MicrosoftNames {
    const Preprocessor &pp;
    common::Buffer *out{};
    uint32_t names[10] = {}; // NOLINT(modernize-avoid-c-arrays)
    unsigned count = 0;
    QualifiedType parameters[10] = {}; // NOLINT(modernize-avoid-c-arrays)
    unsigned parameter_count = 0;

    void write(uint32_t name)
    {
        unsigned i = 0;
        while (i < count && names[i] != name)
            ++i;
        if (i < count) {
            char digit = static_cast<char>('0' + i);
            common::buffer_append(out, &digit, 1);
        } else {
            size_t length = 0;
            const char *text = pp.files.identifiers.spelling(name - 1, &length);
            common::buffer_append(out, text, length);
            common::buffer_string_append(out, "@");
            if (count < 10)
                names[count++] = name;
        }
    }
};

/* [msvc.named] A named class within named namespace or class scopes (a declared-only class too: the key is its declaration's). Incomplete
   classes, local classes, and specializations require additional rules. */
static bool microsoft_class(const SemanticAnalysis &analysis,
                            TokenStream &tokens, EntityIndex e,
                            MicrosoftNames &names)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::ClassType || !x.name || x.instantiation ||
        x.template_record)
        return false;
    for (EntityIndex scope = x.enclosing; scope;
         scope = analysis.entity_table[scope].enclosing) {
        const Entity &s = analysis.entity_table[scope];
        if ((s.kind != Entity::Kind::NamespaceEntity &&
             s.kind != Entity::Kind::ClassType) ||
            !s.name || s.instantiation || s.template_record)
            return false;
    }
    OwnedBuffer key;
    tokens.spelling(x.details().class_key, key.get());
    const char *code = "";
    if (key.size() == 6 && !memcmp(key.data(), "struct", 6))
        code = "U";
    else if (key.size() == 5 && !memcmp(key.data(), "class", 5))
        code = "V";
    else if (key.size() == 5 && !memcmp(key.data(), "union", 5))
        code = "T";
    if (!*code)
        return false;
    common::buffer_string_append(names.out, code);
    names.write(x.name);
    for (EntityIndex scope = x.enclosing; scope;
         scope = analysis.entity_table[scope].enclosing)
        names.write(analysis.entity_table[scope].name);
    common::buffer_string_append(names.out, "@");
    return true;
}

/* [msvc.named] MSVC uses W4 for named enum types regardless of their underlying type. */
static bool microsoft_enum(const SemanticAnalysis &analysis, EntityIndex e,
                           MicrosoftNames &names)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Enumeration || !x.name || x.instantiation ||
        x.template_record)
        return false;
    for (EntityIndex scope = x.enclosing; scope;
         scope = analysis.entity_table[scope].enclosing) {
        const Entity &s = analysis.entity_table[scope];
        if ((s.kind != Entity::Kind::NamespaceEntity &&
             s.kind != Entity::Kind::ClassType) ||
            !s.name || s.instantiation || s.template_record)
            return false;
    }
    common::buffer_string_append(names.out, "W4");
    names.write(x.name);
    for (EntityIndex scope = x.enclosing; scope;
         scope = analysis.entity_table[scope].enclosing)
        names.write(analysis.entity_table[scope].name);
    common::buffer_string_append(names.out, "@");
    return true;
}

static bool microsoft_named_type(const SemanticAnalysis &analysis,
                                 TokenStream &tokens, const Type &type,
                                 MicrosoftNames &names)
{
    if (type.kind == Type::Kind::ClassType)
        return microsoft_class(analysis, tokens, type.entity, names);
    if (type.kind == Type::Kind::Enumeration)
        return microsoft_enum(analysis, type.entity, names);
    return false;
}

static bool microsoft_result(const SemanticAnalysis &analysis,
                             TokenStream &tokens, MicrosoftNames &names,
                             QualifiedType result, unsigned depth);
static bool microsoft_parameters(const SemanticAnalysis &analysis,
                                 TokenStream &tokens, MicrosoftNames &names,
                                 TypeIndex function, unsigned depth,
                                 bool nested);

/* [msvc.cv] Encode indirection to a fundamental or supported class type, including
   cv-qualified nested pointers. Bound recursion independently of the parser. */
static bool microsoft_indirection(const SemanticAnalysis &analysis,
                                  TokenStream &tokens, MicrosoftNames &names,
                                  QualifiedType t, common::Buffer *out,
                                  unsigned depth = 0)
{
    if (depth >= 64 || t.cv().raw() > 3)
        return false;
    const Type &type = analysis.type_table[t.unqualified()];
    const Type &pointee = analysis.type_table[type.operand.unqualified()];
    if (pointee.kind == Type::Kind::Function) {
        if (type.operand.cv() != cv_none || pointee.function_cv != cv_none ||
            pointee.function_ref != RefQualifier::None)
            return false;
        if (type.kind == Type::Kind::Pointer) {
            char prefix = static_cast<char>('P' + t.cv().raw());
            common::buffer_append(out, &prefix, 1);
        } else if (type.kind == Type::Kind::LvalueReference &&
                   t.cv() == cv_none)
            common::buffer_string_append(out, "A");
        else if (type.kind == Type::Kind::RvalueReference && t.cv() == cv_none)
            common::buffer_string_append(out, "$$Q");
        else
            return false;
        common::buffer_string_append(out, "6A");
        return microsoft_result(analysis, tokens, names, pointee.operand,
                                depth + 1) &&
               microsoft_parameters(analysis, tokens, names,
                                    type.operand.unqualified(), depth + 1,
                                    true);
    }
    switch (type.kind) {
    case Type::Kind::Pointer: {
        char prefix = static_cast<char>('P' + t.cv().raw());
        common::buffer_append(out, &prefix, 1);
        common::buffer_string_append(out, "E");
        break;
    }
    case Type::Kind::LvalueReference:
        if (t.cv() != cv_none)
            return false;
        common::buffer_string_append(out, "AE");
        break;
    case Type::Kind::RvalueReference:
        if (t.cv() != cv_none)
            return false;
        common::buffer_string_append(out, "$$QE");
        break;
    default:
        return false;
    }
    if (type.operand.cv().raw() > 3)
        return false;
    char cv = static_cast<char>('A' + type.operand.cv().raw());
    common::buffer_append(out, &cv, 1);
    if (pointee.kind == Type::Kind::Pointer)
        return microsoft_indirection(analysis, tokens, names, type.operand, out,
                                     depth + 1);
    if (pointee.kind == Type::Kind::ClassType ||
        pointee.kind == Type::Kind::Enumeration)
        return microsoft_named_type(analysis, tokens, pointee, names);
    if (pointee.kind != Type::Kind::Fundamental)
        return false;
    const char *code = microsoft_fundamental(pointee.fundamental);
    if (!*code || (type.kind != Type::Kind::Pointer &&
                   pointee.fundamental == FundamentalType::Void))
        return false;
    common::buffer_string_append(out, code);
    return true;
}

/* [msvc.function] Function types share the parameter back-reference table with their
   enclosing signature, including parameter types encountered inside them. */
static bool microsoft_result(const SemanticAnalysis &analysis,
                             TokenStream &tokens, MicrosoftNames &names,
                             QualifiedType result, unsigned depth)
{
    if (depth >= 64)
        return false;
    const Type &r = analysis.type_table[result.unqualified()];
    if (r.kind == Type::Kind::Fundamental) {
        const char *code = microsoft_fundamental(r.fundamental);
        if (!*code || result.cv() != cv_none)
            return false;
        common::buffer_string_append(names.out, code);
        return true;
    }
    if (r.kind == Type::Kind::ClassType || r.kind == Type::Kind::Enumeration) {
        if (result.cv() != cv_none)
            return false;
        common::buffer_string_append(names.out, "?A");
        return microsoft_named_type(analysis, tokens, r, names);
    }
    return microsoft_indirection(analysis, tokens, names, result, names.out,
                                 depth + 1);
}

static bool microsoft_parameters(const SemanticAnalysis &analysis,
                                 TokenStream &tokens, MicrosoftNames &names,
                                 TypeIndex function, unsigned depth,
                                 bool nested)
{
    if (depth >= 64)
        return false;
    const Type &type = analysis.type_table[function];
    auto parameters = analysis.type_table.parameters(function);
    if (parameters.empty() && !type.variadic)
        common::buffer_string_append(names.out, "X");
    else {
        for (QualifiedType p : parameters) {
            const Type &pt = analysis.type_table[p.unqualified()];
            unsigned i = 0;
            while (i < names.parameter_count && !(names.parameters[i] == p))
                ++i;
            if (i < names.parameter_count) {
                char digit = static_cast<char>('0' + i);
                common::buffer_append(names.out, &digit, 1);
                continue;
            }
            bool remember = true;
            if (pt.kind == Type::Kind::Fundamental) {
                const char *code = microsoft_fundamental(pt.fundamental);
                if (p.cv() != cv_none ||
                    pt.fundamental == FundamentalType::Void || !*code)
                    return false;
                common::buffer_string_append(names.out, code);
                remember = code[1] != '\0';
            } else if (pt.kind == Type::Kind::ClassType ||
                       pt.kind == Type::Kind::Enumeration) {
                if (p.cv() != cv_none ||
                    !microsoft_named_type(analysis, tokens, pt, names))
                    return false;
            } else if (!microsoft_indirection(analysis, tokens, names, p,
                                              names.out, depth + 1))
                return false;
            if (remember && names.parameter_count < 10)
                names.parameters[names.parameter_count++] = p;
        }
        if (type.variadic)
            common::buffer_string_append(names.out, "Z");
        else
            common::buffer_string_append(names.out, "@");
    }
    if (nested && type.non_throwing)
        common::buffer_string_append(names.out, "_E");
    else
        common::buffer_string_append(names.out, "Z");
    return true;
}

/* [msvc.rtti] the decorated name of a type that is thrown or caught, as a
   type descriptor's name field (after its "."): a fundamental type's code
   ("H"), or "?A" and a class's or enumeration's ("?AUS@@", "?AW4E@@") */
bool microsoft_type_encoding(const SemanticAnalysis &analysis,
                             TokenStream &tokens, QualifiedType t,
                             common::Buffer *out)
{
    const Type &type = analysis.type_table[t.unqualified()];
    if (type.kind == Type::Kind::Fundamental) {
        const char *code = microsoft_fundamental(type.fundamental);
        if (!*code || type.fundamental == FundamentalType::Void)
            return false;
        common::buffer_string_append(out, code);
        return true;
    }
    if (type.kind == Type::Kind::Pointer) {
        /* a pointer to an object: P E <cv of the pointee> then the pointee's code (void is X, a
           class U<name>@@, no "?A" inside); pointers to functions and members are not written */
        const Type &pointee = analysis.type_table[type.operand.unqualified()];
        if (pointee.kind == Type::Kind::Function ||
            pointee.kind == Type::Kind::PointerToMember ||
            pointee.kind == Type::Kind::Array || type.operand.cv().raw() > 3)
            return false;
        char cv = static_cast<char>('A' + type.operand.cv().raw());
        common::buffer_string_append(out, "PE");
        common::buffer_append(out, &cv, 1);
        if (pointee.kind == Type::Kind::Fundamental &&
            pointee.fundamental == FundamentalType::Void) {
            common::buffer_string_append(out, "X");
            return true;
        }
        if (pointee.kind == Type::Kind::Pointer)
            return microsoft_type_encoding(analysis, tokens, type.operand, out);
        if (pointee.kind == Type::Kind::Fundamental)
            return microsoft_type_encoding(analysis, tokens, type.operand, out);
        MicrosoftNames names{.pp = tokens.pp, .out = out};
        return microsoft_named_type(analysis, tokens, pointee, names);
    }
    MicrosoftNames names{.pp = tokens.pp, .out = out};
    common::buffer_string_append(out, "?A");
    return microsoft_named_type(analysis, tokens, type, names);
}

/* [msvc.function] [msvc.object] [msvc.special]: functions and objects: unsupported type and name
   productions are refused rather than guessed. */
bool microsoft_symbol_name(const SemanticAnalysis &analysis,
                           TokenStream &tokens, EntityIndex e,
                           common::Buffer *out)
{
    const Preprocessor &pp = tokens.pp;
    const Entity &x = analysis.entity_table[e];
    if ((x.kind != Entity::Kind::Function &&
         x.kind != Entity::Kind::Variable) ||
        (!x.name && x.special == Entity::SpecialMember::None) ||
        x.instantiation || x.template_record || x.details().asm_label)
        return false;
    size_t length = 0;
    const char *name = "";
    if (x.name)
        name = pp.files.identifiers.spelling(x.name - 1, &length);
    bool main = !x.enclosing && x.kind == Entity::Kind::Function &&
                length == 4 && !memcmp(name, "main", 4);
    if (x.c_language_linkage || main) {
        common::buffer_append(out, name, length);
        return true;
    }
    if (x.linkage_of_name != Entity::Linkage::External)
        return false;
    bool member = x.enclosing && analysis.entity_table[x.enclosing].kind ==
                                     Entity::Kind::ClassType;
    for (EntityIndex scope = x.enclosing; scope;
         scope = analysis.entity_table[scope].enclosing) {
        const Entity &s = analysis.entity_table[scope];
        if ((s.kind != Entity::Kind::NamespaceEntity &&
             s.kind != Entity::Kind::ClassType) ||
            !s.name || s.instantiation || s.template_record)
            return false;
    }
    if (member && x.access == Access::Inaccessible)
        return false;
    if (x.special != Entity::SpecialMember::None &&
        (!member || !x.nonstatic_member))
        return false;
    if (member && x.kind == Entity::Kind::Variable && x.nonstatic_member)
        return false;
    common::buffer_string_append(out, "?");
    MicrosoftNames names{.pp = pp, .out = out};
    if (x.special == Entity::SpecialMember::Constructor)
        common::buffer_string_append(out, "?0");
    else if (x.special == Entity::SpecialMember::Destructor)
        common::buffer_string_append(out, "?1");
    else if (x.operator_function) {
        const char *code = microsoft_operator(x);
        switch (x.details().allocation) {
        case AllocationFunction::New:
            code = "?2";
            break;
        case AllocationFunction::NewArray:
            code = "?_U";
            break;
        case AllocationFunction::Delete:
            code = "?3";
            break;
        case AllocationFunction::DeleteArray:
            code = "?_V";
            break;
        default:
            break;
        }
        if (!*code)
            return false;
        common::buffer_string_append(out, code);
    } else if (length > 10 && !memcmp(name, "operator\"\"", 10)) {
        /* [msvc.special] a literal operator: ?__K and its suffix (operator"" _x is ??__K_x@@...) */
        common::buffer_string_append(out, "?__K");
        common::buffer_append(out, name + 10, length - 10);
        common::buffer_string_append(out, "@");
    } else
        names.write(x.name);
    for (EntityIndex scope = x.enclosing; scope;
         scope = analysis.entity_table[scope].enclosing)
        names.write(analysis.entity_table[scope].name);
    common::buffer_string_append(out, "@");
    const Type &type = analysis.type_table[x.type.unqualified()];
    if (x.kind == Entity::Kind::Variable) {
        if (x.type.cv().raw() > 3)
            return false;
        char storage = '3';
        if (member) {
            if (x.access == Access::Private)
                storage = '0';
            else if (x.access == Access::Protected)
                storage = '1';
            else
                storage = '2';
        }
        common::buffer_append(out, &storage, 1);
        if (type.kind == Type::Kind::Pointer) {
            if (!microsoft_indirection(analysis, tokens, names, x.type, out))
                return false;
            common::buffer_string_append(out, "E");
            char cv = static_cast<char>('A' + type.operand.cv().raw());
            common::buffer_append(out, &cv, 1);
            return true;
        }
        if (type.kind == Type::Kind::ClassType ||
            type.kind == Type::Kind::Enumeration) {
            if (!microsoft_named_type(analysis, tokens, type, names))
                return false;
            char cv = static_cast<char>('A' + x.type.cv().raw());
            common::buffer_append(out, &cv, 1);
            return true;
        }
        if (type.kind != Type::Kind::Fundamental)
            return false;
        const char *code = microsoft_fundamental(type.fundamental);
        if (!*code || type.fundamental == FundamentalType::Void)
            return false;
        common::buffer_string_append(out, code);
        char cv = static_cast<char>('A' + x.type.cv().raw());
        common::buffer_append(out, &cv, 1);
        return true;
    }
    if (type.kind != Type::Kind::Function || type.function_cv != cv_none ||
        type.function_ref != RefQualifier::None)
        return false;
    if (member) {
        unsigned access = 2, member_kind = 0;
        if (x.access == Access::Private)
            access = 0;
        else if (x.access == Access::Protected)
            access = 1;
        if (!x.nonstatic_member)
            member_kind = 2;
        else if (x.virtual_)
            member_kind = 4;
        char kind = static_cast<char>('A' + 8 * access + member_kind);
        common::buffer_append(out, &kind, 1);
        if (x.nonstatic_member) {
            if (x.member_cv.raw() > 3)
                return false;
            common::buffer_string_append(out, "E");
            if (x.member_ref == RefQualifier::Lvalue)
                common::buffer_string_append(out, "G");
            else if (x.member_ref == RefQualifier::Rvalue)
                common::buffer_string_append(out, "H");
            char cv = static_cast<char>('A' + x.member_cv.raw());
            common::buffer_append(out, &cv, 1);
        }
        common::buffer_string_append(out, "A");
    } else
        common::buffer_string_append(out, "YA");
    if (x.special != Entity::SpecialMember::None)
        common::buffer_string_append(out, "@");
    else if (!microsoft_result(analysis, tokens, names, type.operand, 0))
        return false;
    return microsoft_parameters(analysis, tokens, names, x.type.unqualified(),
                                0, false);
}

} // namespace cplusplus
