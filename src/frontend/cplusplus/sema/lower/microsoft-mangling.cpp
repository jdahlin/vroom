/*
 * microsoft-mangling.cpp: Microsoft's decorated names
 * (doc/SPEC-msvc-mangling.md, whose labels are cited [msvc.*]), of entities;
 * their types are in microsoft-types.cpp, template arguments in
 * microsoft-arguments.cpp.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema
{

void MicrosoftMangler::refuse(const char *label, const char *what)
{
    Location at = context.location(context.translation_unit);
    if (named_at)
        at = *named_at;
    context.not_yet(at, label, what);
}

void MicrosoftMangler::text(std::string_view characters)
{
    common::buffer_append(out, characters.data(), characters.size());
}

/* [msvc.name]: a name longer than the linker takes is replaced by its
   digest */
static void shorten(common::Buffer *out, size_t first)
{
    constexpr size_t longest = 4096;
    size_t length = out->n - first;
    if (length < longest)
        return;
    std::array<uint8_t, 16> digest{};
    common::digest_md5(out->p + first, length, digest);
    out->n = first;
    print(out, "??@");
    for (uint8_t byte : digest) {
        constexpr std::string_view digits = "0123456789abcdef";
        print(out, digits[byte >> 4], digits[byte & 15]);
    }
    print(out, '@');
}

/* [impl.clang]: the functions Microsoft's run-time library calls */
static bool is_entry_point(const Context &context, Function function)
{
    if (function.is_main())
        return true;
    if (!Declaration(function).scope().is_global() ||
        !function.name().is_identifier())
        return false;
    size_t length = 0;
    const char *spelled = context.spelling(function.name(), &length);
    std::string_view name(spelled, length);
    return name == "wmain" || name == "WinMain" || name == "wWinMain" ||
           name == "DllMain" || name == "main";
}

/* [msvc.name]: decorated, but for what has C language linkage, an entry point
   and a variable of the global namespace with internal linkage */
bool MicrosoftMangler::is_decorated(Declaration entity) const
{
    if (entity.has_c_symbol() && !entity.symbol_attributes().overloadable)
        return false;
    if (auto function = entity.as_function())
        return !is_entry_point(context, *function);
    auto variable = entity.as_variable();
    if (variable && variable->specialization())
        return true;
    return Context::is_bound_variable(entity) || !entity.scope().is_global() ||
           !entity.declared_internal();
}

void MicrosoftMangler::identifier(Declaration entity)
{
    size_t length = 0;
    const char *spelled =
        context.spelling(Context::symbol_name(entity), &length);
    text({spelled, length});
}

void MicrosoftMangler::symbol(Declaration entity)
{
    named_at = entity.where();
    if (auto label = entity.symbol_attributes().asm_label) {
        size_t length = 0;
        const char *given = context.spelling(*label, &length);
        text({given, length});
        return;
    }
    size_t first = out->n;
    auto variable = entity.as_variable();
    if (variable && variable->parameter_object())
        parameter_object(*variable);
    else if (is_decorated(entity))
        decorated(entity);
    else
        identifier(entity);
    shorten(out, first);
}

void MicrosoftMangler::static_guard(Variable local, uint32_t number)
{
    named_at = Declaration(local).where();
    size_t first = out->n;
    OwnedBuffer guard;
    print(guard.get(), "$TSS", number);
    text("?");
    source_name({guard.data(), guard.size()});
    scopes(local);
    text("@4HA");
    shorten(out, first);
}

void MicrosoftMangler::thread_guard(Variable local, uint32_t number,
                                    bool shared)
{
    named_at = Declaration(local).where();
    size_t first = out->n;
    if (shared) {
        text("??__J");
        scopes(local);
        text("@5");
        this->number(block_of(local));
    } else {
        OwnedBuffer guard;
        print(guard.get(), "$S", number + 1);
        text("?");
        source_name({guard.data(), guard.size()});
        scopes(local);
        text("@4IA");
    }
    shorten(out, first);
}

/* [msvc.initializer] */
void MicrosoftMangler::initializer_symbol(Variable of, bool destroys)
{
    named_at = Declaration(of).where();
    size_t first = out->n;
    std::string_view code = "??__E";
    if (destroys)
        code = "??__F";
    text(code);
    if (of.scope().owner() && of.scope().owner()->as_class()) {
        decorated(of);
        text("@@");
    } else {
        name(of);
    }
    text("YAXXZ");
    shorten(out, first);
}

void MicrosoftMangler::temporary_exit_symbol(std::string_view temporary)
{
    size_t first = out->n;
    print(out, "??__F", temporary, "@@YAXXZ");
    shorten(out, first);
}

void MicrosoftMangler::structor_symbol(Function function,
                                       MicrosoftStructor which)
{
    structor = function;
    variant = which;
    symbol(function);
}

void MicrosoftMangler::implicit_member_symbol(Class c, bool destructor,
                                              MicrosoftStructor which)
{
    named_at = c.where();
    size_t first = out->n;
    std::string_view code = "??0", type = "@XZ";
    if (destructor)
        switch (which) {
        case MicrosoftStructor::Base:
            code = "??1";
            break;
        case MicrosoftStructor::Complete:
            code = "??_D";
            type = "XXZ";
            break;
        case MicrosoftStructor::VectorDeleting:
            code = "??_E";
            type = "PEAXI@Z";
            break;
        }
    text(code);
    name(c);
    /* (public, and virtual where a base's is) */
    bool virtual_ = destructor && which != MicrosoftStructor::Complete &&
                    c.virtual_destructor_slot();
    if (virtual_)
        text("UEAA");
    else
        text("QEAA");
    text(type);
    shorten(out, first);
}

/* ---- [msvc.table] ---- */

void MicrosoftMangler::signed_number(int64_t value)
{
    auto magnitude = static_cast<uint64_t>(value);
    if (value < 0)
        magnitude = -magnitude;
    number(magnitude, value < 0);
}

void MicrosoftMangler::word(int64_t value)
{
    number(static_cast<uint32_t>(value));
}

void MicrosoftMangler::table_symbol(MicrosoftTable table, Class c,
                                    CheckedSpan<const Class> path)
{
    named_at = c.where();
    size_t first = out->n;
    struct Row {
        std::string_view code, storage;
    };
    static constexpr auto rows =
        std::to_array<Row>({{.code = "??_7", .storage = "6B"},
                            {.code = "??_8", .storage = "7B"},
                            {.code = "??_R2", .storage = ""},
                            {.code = "??_R3", .storage = ""},
                            {.code = "??_R4", .storage = "6B"}});
    const Row &row = rows[static_cast<size_t>(table)];
    text(row.code);
    name(c);
    if (row.storage.empty()) {
        text("8");
    } else {
        text(row.storage);
        for (Class base : path)
            name(base);
        text("@");
    }
    shorten(out, first);
}

void MicrosoftMangler::type_descriptor_symbol(Type of)
{
    size_t first = out->n;
    text("??_R0");
    type(of, Qualified::Result);
    text("@8");
    shorten(out, first);
}

void MicrosoftMangler::base_descriptor_symbol(Class base,
                                              const MicrosoftBase &where)
{
    named_at = base.where();
    size_t first = out->n;
    text("??_R1");
    word(where.within);
    signed_number(where.table_pointer);
    word(where.table_entry);
    number(where.flags);
    name(base);
    text("8");
    shorten(out, first);
}

void MicrosoftMangler::thunk_symbol(const FunctionTableEntry &entry)
{
    Optional<Function> function = entry.overrider.function;
    Class of = entry.overrider.at.of;
    named_at = of.where();
    size_t first = out->n;
    if (entry.overrider.destructor) {
        text("??_E");
        name(of);
    } else {
        text("?");
        name(*function);
    }
    /* (one that changes the result is public) */
    MemberAccess access = MemberAccess::Public;
    if (function && !entry.thunk.adjusts_result())
        access = function->member_access();
    std::string_view constant = "WQ", displaced = "4";
    if (access == MemberAccess::Private) {
        constant = "GA";
        displaced = "0";
    } else if (access == MemberAccess::Protected) {
        constant = "OI";
        displaced = "2";
    }
    const MicrosoftThunk &thunk = entry.thunk;
    if (thunk.displacement && thunk.base_table) {
        text("$R");
        text(displaced);
        word(thunk.base_table);
        word(thunk.base_entry);
        word(thunk.displacement);
        word(thunk.this_constant);
    } else if (thunk.displacement) {
        text("$");
        text(displaced);
        word(thunk.displacement);
        word(-thunk.this_constant);
    } else if (thunk.this_constant) {
        text(constant.substr(0, 1));
        word(-thunk.this_constant);
    } else {
        text(constant.substr(1));
    }
    if (entry.overrider.destructor)
        text("EAAPEAXI@Z");
    else
        function_signature(entry.covariant_of.value_or(*function));
    shorten(out, first);
}

void MicrosoftMangler::table_call_symbol(Function function, uint32_t entry)
{
    Class of = *function.object_class();
    named_at = Declaration(function).where();
    size_t first = out->n;
    text("??_9");
    name(of);
    text("$B");
    number(entry);
    text("A");
    convention(function.parameters().declared().convention);
    shorten(out, first);
}

void MicrosoftMangler::thrown_type(Type of)
{
    type(of, Qualified::Result);
}

void MicrosoftMangler::copy_closure_symbol(Class c, Type reference)
{
    named_at = c.where();
    size_t first = out->n;
    text("??_O");
    name(c);
    text("QEAAX");
    type(reference, Qualified::Drop);
    text("@Z");
    shorten(out, first);
}

void MicrosoftMangler::type_name(Type of)
{
    text(".");
    type(of, Qualified::Result);
}

/* `?` <name> <type-encoding> */
void MicrosoftMangler::decorated(Declaration entity)
{
    text("?");
    name(entity);
    if (auto function = entity.as_function())
        function_encoding(*function, is_decorated(entity));
    else
        variable_encoding(*entity.as_variable());
}

/* ---- [msvc.name] ---- */

void MicrosoftMangler::source_name(std::string_view identifier)
{
    for (uint32_t i = 0; i < references.name_count; i++) {
        References::Written earlier = references.names[i];
        if (std::string_view(out->p + earlier.first, earlier.length) !=
            identifier)
            continue;
        print(out, i);
        return;
    }
    if (references.name_count < references.names.size())
        references.names[references.name_count++] = {
            .first = out->n, .length = identifier.size()};
    text(identifier);
    text("@");
}

void MicrosoftMangler::source_name(Name identifier)
{
    size_t length = 0;
    const char *spelled = context.spelling(identifier, &length);
    source_name({spelled, length});
}

/* a name and those of the scopes around it, the innermost first, up to `@` */
void MicrosoftMangler::name(Declaration entity)
{
    unqualified_name(entity);
    scopes(entity);
    text("@");
}

/* the namespace or class that is around a closure type which its context
   does not say */
static Scope unit_region(Scope region)
{
    while (region.kind() != ScopeKind::Namespace &&
           region.kind() != ScopeKind::Class)
        region = *region.enclosing();
    return region;
}

/* where an entity is named to be, or the function whose block or whose
   default argument it is in */
struct NamedIn {
    Scope region;
    Optional<Function> function;
};
static NamedIn named_in(Declaration entity)
{
    Scope region = entity.scope().outside_template_parameters();
    if (auto c = entity.as_class(); c && c->is_closure()) {
        Closure closure = *c->closure();
        auto within = closure.context();
        bool counted = !closure.default_argument_of() ||
                       Context::closure_numbered(closure);
        if (within && within->as_class())
            return {.region = within->as_class()->members(), .function = {}};
        if (within && counted) {
            if (auto function = within->as_function())
                return {.region = region, .function = function};
            region = within->scope().outside_template_parameters();
        } else {
            region = unit_region(region);
        }
    }
    /* (a variable or function that a block declares and does not define is
       the namespace's) */
    bool elsewhere = entity.as_function().has_value();
    if (auto variable = entity.as_variable())
        elsewhere = !variable->is_defined();
    if (region.is_block() && elsewhere)
        region = region.namespace_or_block();
    if (region.is_block() || region.kind() == ScopeKind::FunctionParameters) {
        if (auto function = region.function(); function && !elsewhere)
            return {.region = region, .function = function};
        region = unit_region(region);
    }
    return {.region = region, .function = {}};
}

void MicrosoftMangler::scopes(Declaration entity)
{
    Declaration at = entity;
    while (true) {
        NamedIn in = named_in(at);
        if (in.function) {
            local_scope(at);
            decorated(*in.function);
            return;
        }
        auto owner = in.region.owner();
        if (in.region.is_global() || !owner)
            return;
        unqualified_name(*owner);
        at = *owner;
    }
}

uint32_t MicrosoftMangler::block_of(Declaration entity)
{
    uint32_t block = context.block_number(entity);
    if (!block)
        refuse("msvc.name", "the block of this entity in a Microsoft name");
    return block;
}

/* [msvc.name]: ?<number>?, which of its function's blocks declares the
   entity, before the function's own decorated name */
void MicrosoftMangler::local_scope(Declaration entity)
{
    uint32_t block = 0;
    auto c = entity.as_class();
    if (c && c->is_closure())
        block = 1;
    else if (!has_local_symbol(entity))
        block = block_of(entity);
    else if (entity.name() == Name(0) && !context.named_after(entity))
        return;
    else
        /* (one of the unit alone is numbered by its name's uses) */
        block = context.local_unit_number(entity) + 2;
    text("?");
    number(block);
    text("?");
}

void MicrosoftMangler::unqualified_name(Declaration entity)
{
    if (auto function = entity.as_function()) {
        if (auto made = function->specialization()) {
            template_name(*made, entity);
            text("@");
            return;
        }
        plain_name(entity);
        return;
    }
    Optional<Specialization> made;
    if (auto variable = entity.as_variable())
        made = variable->specialization();
    if (auto c = entity.as_class())
        made = c->specialization();
    if (!made) {
        plain_name(entity);
        return;
    }
    /* [msvc.name]: a class's or variable's template-id is one name */
    for (const TemplateId &id : written_ids)
        if (id.of == entity.index()) {
            source_name({template_ids.data() + id.first, id.length});
            return;
        }
    OwnedBuffer written;
    {
        Restore<common::Buffer *> apart(out, written.get());
        template_name(*made, entity);
    }
    written_ids.append({.of = entity.index(),
                        .first = template_ids.size(),
                        .length = written.size()});
    common::buffer_append(template_ids.get(), written.data(), written.size());
    source_name({written.data(), written.size()});
}

void MicrosoftMangler::template_name(Specialization specialization,
                                     Declaration entity)
{
    Restore<References> own(references, References{});
    text("?$");
    plain_name(entity);
    template_arguments(specialization);
}

/* [msvc.special]: the name of an operator function */
void MicrosoftMangler::operator_name(Name name)
{
    if (name.is_allocation()) {
        std::string_view code = "?2";
        if (name.is_deallocation() && name.is_array_allocation())
            code = "?_V";
        else if (name.is_deallocation())
            code = "?3";
        else if (name.is_array_allocation())
            code = "?_U";
        text(code);
        return;
    }
    struct Row {
        PreprocessingOpOrPunc token;
        std::string_view code;
    };
    using enum PreprocessingOpOrPunc;
    static constexpr auto rows = std::to_array<Row>({
        {.token = Equal, .code = "?4"},
        {.token = GreaterGreater, .code = "?5"},
        {.token = LessLess, .code = "?6"},
        {.token = Exclamation, .code = "?7"},
        {.token = EqualEqual, .code = "?8"},
        {.token = ExclamationEqual, .code = "?9"},
        {.token = LeftBracket, .code = "?A"},
        {.token = Arrow, .code = "?C"},
        {.token = Star, .code = "?D"},
        {.token = PlusPlus, .code = "?E"},
        {.token = MinusMinus, .code = "?F"},
        {.token = Minus, .code = "?G"},
        {.token = Plus, .code = "?H"},
        {.token = Ampersand, .code = "?I"},
        {.token = ArrowStar, .code = "?J"},
        {.token = Slash, .code = "?K"},
        {.token = Percent, .code = "?L"},
        {.token = Less, .code = "?M"},
        {.token = LessEqual, .code = "?N"},
        {.token = Greater, .code = "?O"},
        {.token = GreaterEqual, .code = "?P"},
        {.token = Comma, .code = "?Q"},
        {.token = LeftParenthesis, .code = "?R"},
        {.token = Tilde, .code = "?S"},
        {.token = Caret, .code = "?T"},
        {.token = Bar, .code = "?U"},
        {.token = AmpersandAmpersand, .code = "?V"},
        {.token = BarBar, .code = "?W"},
        {.token = StarEqual, .code = "?X"},
        {.token = PlusEqual, .code = "?Y"},
        {.token = MinusEqual, .code = "?Z"},
        {.token = SlashEqual, .code = "?_0"},
        {.token = PercentEqual, .code = "?_1"},
        {.token = GreaterGreaterEqual, .code = "?_2"},
        {.token = LessLessEqual, .code = "?_3"},
        {.token = AmpersandEqual, .code = "?_4"},
        {.token = BarEqual, .code = "?_5"},
        {.token = CaretEqual, .code = "?_6"},
        {.token = Count, .code = "?__L"},
        {.token = Spaceship, .code = "?__M"},
    });
    PreprocessingOpOrPunc token = name.operator_token();
    for (const Row &row : rows)
        if (row.token == token) {
            text(row.code);
            return;
        }
    VBUG("an operator function of no decorated name");
}

/* the first named member of an anonymous union's variable is not in its name:
   [msvc.name] numbers the union */
static bool is_anonymous_object(Variable variable)
{
    auto c = variable.type().as_class();
    return variable.name() == Name(0) && c && c->anonymous_object();
}

/* an entity's name without its scopes and template arguments */
void MicrosoftMangler::plain_name(Declaration entity)
{
    Name name = entity.name();
    if (name.is_constructor()) {
        text("?0");
        return;
    }
    if (name.is_destructor()) {
        MicrosoftStructor which = MicrosoftStructor::Base;
        if (structor && Declaration(*structor) == entity)
            which = variant;
        static constexpr std::array<std::string_view, 3> codes = {"?1", "?_D",
                                                                  "?_E"};
        text(codes[static_cast<size_t>(which)]);
        return;
    }
    if (auto c = entity.as_class(); c && c->is_closure()) {
        closure_name(*c->closure());
        return;
    }
    OwnedBuffer made;
    if (entity.as_namespace() && name == Name(0)) {
        names_unit_local = true;
        /* (another unit's must be another name: the run time compares the
           names of types) */
        uint64_t unit = 0;
        if (auto path = context.main_path)
            unit = common::digest_xxh3(*path, strlen(*path)) & UINT32_MAX;
        std::array<char, 8> digits{};
        size_t count = 0;
        do {
            digits[digits.size() - ++count] = "0123456789ABCDEF"[unit & 15];
            unit >>= 4;
        } while (unit);
        print(made.get(), "?A0x",
              Text{.data = digits.data() + digits.size() - count,
                   .length = count});
        source_name({made.data(), made.size()});
        return;
    }
    bool internal = entity.declared_internal();
    if (auto t = entity.as_template())
        if (auto pattern = t->pattern())
            internal = pattern->declared_internal();
    if (internal)
        names_unit_local = true;
    if (name.is_allocation() || name.is_operator()) {
        operator_name(name);
        return;
    }
    if (name.is_conversion()) {
        text("?B");
        return;
    }
    if (name.is_literal_operator()) {
        /* (without `operator""`) */
        constexpr size_t prefix = 10;
        size_t length = 0;
        const char *spelled = context.spelling(name, &length);
        text("?__K");
        source_name({spelled + prefix, length - prefix});
        return;
    }
    auto variable = entity.as_variable();
    if (Context::is_bound_variable(entity) ||
        (variable && is_anonymous_object(*variable))) {
        Declaration numbered = entity;
        if (is_anonymous_object(*variable))
            numbered = *variable->type().as_class();
        print(made.get(), "$S", context.unit_number(numbered) + 1);
        source_name({made.data(), made.size()});
        return;
    }
    if (name == Name(0)) {
        unnamed_type_name(entity);
        return;
    }
    source_name(Context::symbol_name(entity));
}

/* [msvc.name]: <lambda_N>, numbered within its function, class or variable */
void MicrosoftMangler::closure_name(Closure closure)
{
    OwnedBuffer made;
    print(made.get(), "<lambda_");
    if (!Context::closure_numbered(closure)) {
        names_unit_local = true;
        print(made.get(), context.unit_number(closure.type()), '>');
        source_name({made.data(), made.size()});
        return;
    }
    uint32_t parameter = closure.default_argument_of();
    if (parameter)
        print(made.get(), parameter, '_');
    uint32_t count = 1;
    for (auto other = closure.previous(); other; other = other->previous())
        if (other->default_argument_of() == parameter)
            count++;
    print(made.get(), count, '>');
    source_name({made.data(), made.size()});
    auto within = closure.context();
    if (within && (within->as_variable() || within->as_data_member()))
        unqualified_name(*within);
}

/* [msvc.name]: an unnamed class or enumeration is named after the first
   declarator of its declaration, or an enumeration after its first
   enumerator */
void MicrosoftMangler::unnamed_type_name(Declaration entity)
{
    OwnedBuffer made;
    Optional<Name> after = context.named_after(entity);
    std::string_view kind = "<unnamed-type-";
    if (auto enumeration = entity.as_enumeration(); enumeration && !after)
        if (auto first = enumeration->enumerators().begin();
            first != enumeration->enumerators().end()) {
            after = (*first).name();
            kind = "<unnamed-enum-";
        }
    print(made.get(), Text{.data = kind.data(), .length = kind.size()});
    if (after) {
        size_t length = 0;
        const char *spelled = context.spelling(*after, &length);
        print(made.get(), Text{.data = spelled, .length = length});
    } else {
        names_unit_local = names_unit_local || has_local_symbol(entity) ||
                           entity.scope().kind() == ScopeKind::Namespace;
        print(made.get(), "$S", context.unit_number(entity) + 1);
    }
    print(made.get(), '>');
    source_name({made.data(), made.size()});
}

/* ---- [msvc.function] ---- */

/* <function-class> <type>, or 9 of one of C language linkage */
void MicrosoftMangler::function_encoding(Function function, bool decorated)
{
    if (!decorated) {
        text("9");
        return;
    }
    if (function.has_c_language_linkage() &&
        function.symbol_attributes().overloadable)
        text("$$J0");
    function_class(function);
    function_signature(function);
}

void MicrosoftMangler::function_class(Function function)
{
    if (!function.member_of()) {
        text("Y");
        return;
    }
    /* (in the order of an ordinary, a static and a virtual member) */
    std::string_view letters = "QSU";
    /* (a lambda's __invoke, which has no name in a program, is private) */
    bool invoker = function.member_of()->is_closure() &&
                   !function.name().is_operator() &&
                   !function.is_called_on_object();
    if (invoker || function.member_access() == MemberAccess::Private)
        letters = "ACE";
    else if (function.member_access() == MemberAccess::Protected)
        letters = "IKM";
    size_t which = 0;
    if (!function.is_called_on_object())
        which = 1;
    else if (function.is_virtual() &&
             (structor != Optional<Function>(function) ||
              variant != MicrosoftStructor::Complete))
        which = 2;
    text(letters.substr(which, 1));
}

void MicrosoftMangler::this_qualifiers(FunctionQualifiers of)
{
    pointer_extension(of.cv, none_value);
    if (of.ref == RefQualifier::Lvalue)
        text("G");
    else if (of.ref == RefQualifier::Rvalue)
        text("H");
    qualifiers(of.cv, false);
}

void MicrosoftMangler::convention(CallingConvention of)
{
    switch (of) {
    case CallingConvention::Standard:
        text("A");
        return;
    case CallingConvention::PreserveMost:
        text("U");
        return;
    case CallingConvention::Arm64Vector:
        refuse("msvc.function", "a vector function in a Microsoft name");
        return;
    case CallingConvention::PreserveNone:
        refuse("msvc.function", "a preserve_none function in a Microsoft name");
        return;
    case CallingConvention::PreserveAll:
        refuse("msvc.function", "a preserve_all function in a Microsoft name");
        return;
    }
}

void MicrosoftMangler::function_signature(Function function)
{
    ParameterList parameters = function.parameters();
    if (function.is_called_on_object())
        this_qualifiers(parameters.object_qualifiers());
    convention(parameters.declared().convention);
    if (function.name().is_destructor() &&
        structor == Optional<Function>(function) &&
        variant != MicrosoftStructor::Base) {
        if (variant == MicrosoftStructor::Complete)
            text("XXZ");
        else
            text("PEAXI@Z");
        return;
    }
    if (function.is_constructor() || function.name().is_destructor())
        text("@");
    else
        return_type(function);
    if (parameters.empty() && !parameters.variadic()) {
        text("XZ");
        return;
    }
    for (Parameter p : parameters) {
        if (p.explicit_object)
            text("_V");
        parameter(p.type, p.adjustment);
        if (p.object_size)
            pass_object_size(p.object_size);
    }
    if (parameters.variadic())
        text("ZZ");
    else
        text("@Z");
}

/* a function's return type: of a deduced one what is written, since a
   caller of the declaration alone does not know what is deduced */
void MicrosoftMangler::return_type(Function function)
{
    Function declared = function;
    if (auto made = function.specialization())
        declared = *made->of().pattern()->as_function();
    auto of = function.member_of();
    if (of && of->is_closure()) {
        /* (its other members' is the call operator's) */
        Declaration call = *of->closure()->call_operator();
        if (auto generic = call.as_template())
            call = *generic->pattern();
        declared = *call.as_function();
        if (function.name().is_conversion()) {
            text("P6");
            function_type(*function.return_type()
                               .as_pointer()
                               ->pointee()
                               .as_function_type(),
                          false, declared.declared_return_type());
            return;
        }
        if (declared.declared_return_type().has_placeholder()) {
            text("?A?");
            if (declared.declared_return_type().is_decltype_auto())
                source_name("<decltype-auto>");
            else
                source_name("<auto>");
        }
        text("@");
        return;
    }
    if (function.deduces_return()) {
        if (function.specialization())
            placeholder_return(declared.declared_return_type(),
                               function.return_type(), Qualified::Result);
        else
            text("@");
        return;
    }
    Type returned = function.return_type();
    if (returned.is_void())
        returned = returned.unqualified();
    type(returned, Qualified::Result);
}

void MicrosoftMangler::placeholder_return(Type written, Type deduced,
                                          Qualified qualified)
{
    if (written.is_placeholder() || written.is_decltype_auto()) {
        if (qualified == Qualified::Result)
            text("?");
        if (qualified != Qualified::Drop)
            qualifiers(written.qualifiers(), false);
        if (written.is_decltype_auto())
            text("_T");
        else
            text("_P");
        return;
    }
    if (function_placeholder_return(written, deduced))
        return;
    CvQualifiers cv = written.qualifiers();
    if (qualified == Qualified::Keep)
        qualifiers(cv, false);
    Type referred = written;
    if (auto pointer = written.as_pointer()) {
        referred = pointer->pointee();
        deduced = deduced.as_pointer()->pointee();
        pointer_letter(cv);
    } else if (auto reference = written.as_reference()) {
        referred = reference->referred();
        deduced = deduced.as_reference()->referred();
        if (reference->is_lvalue())
            text("A");
        else
            text("$$Q");
    } else if (auto member = written.as_member_pointer();
               member && !member->to_function()) {
        referred = member->member_type();
        pointer_letter(cv);
        pointer_extension(cv, referred);
        qualifiers(referred.qualifiers(), true);
        name(*member->class_type().as_class());
        placeholder_return(referred, deduced.as_member_pointer()->member_type(),
                           Qualified::Drop);
        return;
    } else {
        refuse("msvc.function", "this deduced return type in a Microsoft name");
        return;
    }
    pointer_extension(cv, referred);
    placeholder_return(referred, deduced, Qualified::Keep);
}

/* ... a pointer to a function or member function that returns a placeholder:
   the type `deduced` is, with that placeholder */
bool MicrosoftMangler::function_placeholder_return(Type written, Type deduced)
{
    CvQualifiers cv = written.qualifiers();
    if (auto pointer = written.as_pointer()) {
        auto function = pointer->pointee().as_function_type();
        if (!function)
            return false;
        Type pointee = deduced.as_pointer()->pointee();
        pointer_letter(cv);
        pointer_extension(cv, pointee);
        text("6");
        function_type(*pointee.as_function_type(), false,
                      function->return_type());
        return true;
    }
    auto member = written.as_member_pointer();
    if (!member || !member->to_function())
        return false;
    auto made = *deduced.as_member_pointer();
    Type designated = made.member_type();
    pointer_letter(cv);
    pointer_extension(cv, designated);
    text("8");
    name(*made.class_type().as_class());
    function_type(*designated.as_function_type(), true,
                  member->member_type().as_function_type()->return_type());
    return true;
}

bool MicrosoftMangler::referenced(const References::Parameter &wanted)
{
    for (uint32_t i = 0; i < references.parameter_count; i++)
        if (references.parameters[i] == wanted) {
            print(out, i);
            return true;
        }
    return false;
}

void MicrosoftMangler::remember(const References::Parameter &written)
{
    if (references.parameter_count < references.parameters.size())
        references.parameters[references.parameter_count++] = written;
}

/* [msvc.function]: a parameter, or the digit of an earlier one of its type.
   One declared as an array is a const pointer, and no reference to a
   pointer's */
void MicrosoftMangler::parameter(Type of, ParameterAdjustment adjustment)
{
    if (adjustment == ParameterAdjustment::Array)
        of = of.unqualified();
    References::Parameter asked{.type = of.stored(), .adjustment = adjustment};
    if (referenced(asked))
        return;
    size_t first = out->n;
    if (adjustment == ParameterAdjustment::Array)
        type(of.qualified({.const_ = true}), Qualified::Drop);
    else
        type(of, Qualified::Drop);
    if (out->n - first > 1)
        remember(asked);
}

/* [impl.clang], pass_object_size: the size's parameter is written as an
   enumeration of clang's */
void MicrosoftMangler::pass_object_size(uint8_t object_size)
{
    References::Parameter asked{.type = {}, .object_size = object_size};
    if (referenced(asked))
        return;
    OwnedBuffer made;
    if (Parameter::object_size_is_dynamic(object_size))
        print(made.get(), "__pass_dynamic_object_size");
    else
        print(made.get(), "__pass_object_size");
    print(made.get(), Parameter::object_size_type(object_size));
    artificial_type("W4", {made.data(), made.size()}, true);
    remember(asked);
}

/* ---- [msvc.object] ---- */

void MicrosoftMangler::variable_encoding(Variable variable)
{
    Scope region = variable.scope().outside_template_parameters();
    if (region.kind() == ScopeKind::Class) {
        if (variable.member_access() == MemberAccess::Private)
            text("0");
        else if (variable.member_access() == MemberAccess::Protected)
            text("1");
        else
            text("2");
    } else if (region.is_block() && variable.is_defined()) {
        text("4");
    } else {
        text("3");
    }
    Type of = variable.type();
    CvQualifiers cv = of.qualifiers();
    if (auto array = of.as_array()) {
        /* (an array as a pointer to its first element, without the E of a
           64-bit one) */
        Type element = array->element();
        pointer_letter(element.qualifiers());
        type(element, Qualified::Keep);
        if (element.as_array())
            text("A");
        else
            qualifiers(element.qualifiers(), false);
        return;
    }
    type(of, Qualified::Drop);
    if (auto pointer = of.as_pointer()) {
        if (!of.is_narrow_pointer())
            pointer_extension(cv, none_value);
        qualifiers(pointer->pointee().qualifiers(), false);
    } else if (auto reference = of.as_reference()) {
        pointer_extension(cv, none_value);
        qualifiers(reference->referred().qualifiers(), false);
    } else if (auto member = of.as_member_pointer()) {
        pointer_extension(cv, none_value);
        qualifiers(member->member_type().qualifiers(), true);
        name(*member->class_type().as_class());
    } else {
        qualifiers(cv, false);
    }
}

} // namespace cplusplus::sema

} // extern "C++"
