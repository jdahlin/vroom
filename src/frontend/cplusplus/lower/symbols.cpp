/* symbols.cpp: symbols: functions and variables, constructors and destructors called (lower-internal.h) */
#include "lower-internal.h"
#include "common/span.h"

namespace cplusplus::lowering
{

/* ---- symbols -------------------------------------------------------- */

void c_lowering::spelling(entity_index e, owned_buffer &out)
{
    uint32_t id = analysis.entity_table[e].name;
    if (!id)
        return;
    size_t length = 0;
    /* the identifier's number is the preprocessor's plus one */
    const char *s = tokens.pp.identifier_spelling(id - 1, &length);
    common::buffer_append(out.get(), s, length);
}

/* the storage and flags of the symbol of e, a function or a variable not
   local to a function */
void c_lowering::symbol_linkage(entity_index e, int &storage,
                                uint32_t &flags) const
{
    const entity &x = analysis.entity_table[e];
    storage = cc::AST_STORAGE_NONE;
    if (x.linkage_of_name == entity::Linkage::internal &&
        !analysis.specialization_visible(e))
        storage = cc::AST_STORAGE_STATIC;
    /* [impl.clang] clang gives an overloadable function a mangled
       name even with C language linkage; its definition here (glibc's
       static fortify printf, beside the library's printf) keeps the plain
       name, so it must be local.  Not an extern inline gnu_inline one
       (glibc's fortify read): it is never emitted, its address and calls
       are the library's; local, it was emitted where its address was
       taken, and its __read_alias call (asm "read") bound to itself */
    else if (x.defined && x.c_language_linkage &&
             x.gnu_flags.has(GnuFlag::overloadable) &&
             !(x.gnu_flags.has(GnuFlag::inline_definition) && x.inline_))
        storage = cc::AST_STORAGE_STATIC;
    /* [impl.clang]: an entity whose type has no linkage (an unnamed
       class's) cannot be named in another translation unit, so its symbol
       is local, its name unmangled as an external one's */
    /* (a deduced return type is not part of the declared type,
       [dcl.spec.auto]/3: a function returning a closure keeps its
       linkage) */
    else if (x.defined && !x.placeholder_return && without_linkage(x.type))
        storage = cc::AST_STORAGE_STATIC;
    else if (!x.defined && x.kind == entity::Kind::variable)
        storage = cc::AST_STORAGE_EXTERN;
    flags = cc::AST_SYMBOL_FLAG_GLOBAL;
    /* [basic.def.odr]/11: an inline function or variable is defined in
       every translation unit that odr-uses it: emitted where referenced,
       weak so that the copies link as one, in a COMDAT group
       ([abi:vague-inline]) */
    entity_details::InstantiationKind explicit_ =
        analysis.explicitly_instantiated(e);
    if (explicit_ == entity_details::InstantiationKind::definition)
        /* [temp.explicit]/10's explicit instantiation definition: emitted
           whether used or not, weak (clang's weak_odr) */
        flags |= cc::AST_SYMBOL_FLAG_WEAK | cc::AST_SYMBOL_FLAG_COMDAT;
    else if (x.inline_ &&
             explicit_ != entity_details::InstantiationKind::declaration &&
             !x.gnu_flags.has(GnuFlag::inline_definition))
        /* (an inline gnu_inline function is not emitted at all: a plain
           global symbol, C's GNU extern inline, gnu_attributes) */
        flags |= cc::AST_SYMBOL_FLAG_LINKONCE | cc::AST_SYMBOL_FLAG_WEAK |
                 cc::AST_SYMBOL_FLAG_COMDAT;
    /* [depr.static.constexpr]/1, [dcl.constexpr]/1 [impl.clang]: an inline
       member's redeclaration at namespace scope, and a definition there
       that adds constexpr, emitted here, weak (weak_odr) */
    for (entity_index member : analysis.weak_static_members)
        if (member == e)
            flags = cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_WEAK |
                    cc::AST_SYMBOL_FLAG_COMDAT;
    /* [class.local]: a member of a local class has no linkage
       ([basic.link]/8); [impl.clang] its symbol is local unless the
       outermost function the class is in is inline or templated (then
       its copies link as one); so is a member of a closure type of
       namespace scope, unless an inline variable's initializer has it */
    /* [impl.clang] a friend defined with a local type in its signature has
       a local symbol (no other translation unit has the type) */
    if (analysis.defined_by_friend(e) &&
        analysis.type_without_external_linkage(x.type)) {
        storage = cc::AST_STORAGE_STATIC;
        flags = cc::AST_SYMBOL_FLAG_GLOBAL;
    }
    if ((local_class_function(e) ||
         (x.enclosing &&
          (analysis.entity_table[x.enclosing].details().lambda ||
           (analysis.entity_table[x.enclosing].kind ==
                entity::Kind::class_type &&
            analysis.entity_table[x.enclosing].instantiation &&
            analysis.type_without_external_linkage(
                analysis.entity_table[x.enclosing].type, true, true))))) &&
        !visible_local_class(analysis.entity_table, x.enclosing)) {
        storage = cc::AST_STORAGE_STATIC;
        flags = cc::AST_SYMBOL_FLAG_GLOBAL;
    }
    if (x.defined && analysis.unit_local(e))
        storage = cc::AST_STORAGE_STATIC;
    /* a local symbol is nothing another unit's replaces */
    if (storage == cc::AST_STORAGE_STATIC)
        flags = cc::AST_SYMBOL_FLAG_GLOBAL;
}

/* [abi:rtti]: the std::type_info objects of the fundamental types and of
   pointers to them are in the C++ run-time library (libc++abi, libsupc++);
   a class's, an enumeration's or a function's is the compiler's to emit */
bool c_lowering::typeinfo_in_runtime(type_index t) const
{
    const struct type &r = analysis.type_table[t];
    if (r.kind == type::Kind::fundamental)
        return true;
    /* [impl.clang]: the pointer's pointee one level down only (int *, not
       int **) */
    return r.kind == type::Kind::pointer &&
           analysis.type_table[r.operand.unqualified()].kind ==
               type::Kind::fundamental;
}

/* the scopes of entity e, outermost first, and its name, as a reader writes
   them ("ns::C<...>::f"; an unnamed namespace "(anonymous namespace)") */
void c_lowering::qualified_entity_name(entity_index e,
                                       common::Buffer *out) const
{
    const entity &x = analysis.entity_table[e];
    if (x.enclosing &&
        analysis.entity_table[x.enclosing].kind != entity::Kind::function) {
        qualified_entity_name(x.enclosing, out);
        common::buffer_string_append(out, "::");
    }
    size_t length = 0;
    const char *text = "";
    if (x.name)
        text = analysis.identifier_text(x.name, &length);
    if (!x.name && x.kind == entity::Kind::namespace_entity)
        common::buffer_string_append(out, "(anonymous namespace)");
    else if (!x.name && x.special != entity::SpecialMember::none)
        common::buffer_string_append(out, "(special member)");
    else if (!x.name)
        common::buffer_string_append(out, "(unnamed)");
    else
        common::buffer_append(out, text, length);
    if (x.instantiation && x.kind != entity::Kind::namespace_entity)
        common::buffer_string_append(out, "<...>");
}

/* the failure's description of entity e: its kind and name, then the
   reason (lead and why), and where e is declared */
void c_lowering::describe_entity(entity_index e, const char *lead,
                                 const owned_buffer &why)
{
    if (failure.entity_text[0])
        return;
    const entity &x = analysis.entity_table[e];
    owned_buffer text;
    const char *kind = "variable";
    if (x.kind == entity::Kind::function) {
        kind = "function";
        if (x.special == entity::SpecialMember::destructor)
            kind = "destructor";
        else if (x.special != entity::SpecialMember::none)
            kind = "constructor";
        else if (x.conversion_function)
            kind = "conversion function";
        else if (x.operator_function)
            kind = "operator function";
    }
    common::buffer_string_append(text.get(), kind);
    if (x.instantiation)
        common::buffer_string_append(text.get(), " template specialization");
    common::buffer_string_append(text.get(), " '");
    qualified_entity_name(e, text.get());
    common::buffer_string_append(text.get(), "': ");
    common::buffer_string_append(text.get(), lead);
    common::buffer_append(text.get(), why.data(), why.size());
    size_t n = text.size();
    if (n >= sizeof(failure.entity_text))
        n = sizeof(failure.entity_text) - 1;
    memcpy(failure.entity_text, text.data(), n);
    failure.entity_text[n] = 0;
    entity_index declared = e;
    if (x.instantiation && x.kind == entity::Kind::function &&
        analysis.specialized_template(e))
        declared = analysis.specialized_template(e);
    const entity &d = analysis.entity_table[declared];
    if (d.first_declaration)
        failure.entity_at =
            analysis.entity_table.declaration(d.first_declaration)
                .node.first_token();
}

/* the C type of t without its cv-qualifiers, an array's elements' too */
cc::ast_qualified_type c_lowering::writable_type(qualified_type t,
                                                 token_index at)
{
    const struct type &r = record(t);
    if (r.kind != type::Kind::array)
        return type(qualified_type::make(t.unqualified(), cv_none), at);
    cc::ast_qualified_type element = writable_type(r.operand, at);
    return cc::ast_builder_type_array(c, element, r.bound, true);
}

/* the C symbol of a function or variable, made at its first use: named by
   its symbol (itanium_symbol_name) if it has one, by its identifier if it
   is automatic */
uint32_t c_lowering::symbol(entity_index e, token_index at, int variant)
{
    cover_tables();
    /* (a copy: mangling the symbol makes entities, which moves the table) */
    const entity x = analysis.entity_table[e];
    if (x.details().unsupported_body && !declaring_symbols) {
        /* [temp.inst]/4: the definition of a member function used: its body
           has a construct the analysis has no rules for */
        const unsupported_construct &u =
            analysis.body_failures[x.details().unsupported_body - 1];
        failure.subclause = u.subclause;
        failure.file = u.file;
        failure.line = u.line;
        failure.function = u.function;
        failure.detail = u.detail;
        failure.front_end = true;
        return fail("a function whose body is not supported",
                    u.node.first_token());
    }
    if (x.kind == entity::Kind::variable && x.automatic && !x.defined &&
        !declaring_symbols && !symbols[e])
        /* [dcl.init.aggr]/5.1: the `this` of a default member initializer
           analysed for an aggregate's value: no object of it is made */
        return fail("a default member initializer that names members of the "
                    "aggregate it initializes",
                    at);
    if (x.member_body_deferred && !declaring_symbols &&
        analysis.explicitly_instantiated(e) !=
            entity_details::InstantiationKind::declaration) {
        fail("a template member whose definition was not instantiated", at);
        owned_buffer why;
        common::buffer_string_append(why.get(),
                                     "the analysis found no use that needs it");
        describe_entity(e, "", why);
        return 0;
    }
    if (!declaring_symbols)
        for (const dropped_function &d : dropped_functions)
            if (d.entity == e) {
                failure = d.failure;
                return 0;
            }
    if (!declaring_symbols)
        used_symbols[e] = 1;
    /* [impl.clang] (-mconstructor-aliases, every ELF target): the complete
       object variant of a structor with internal linkage and no virtual
       base is not an alias but the base object one itself (clang replaces
       a discardable symbol's uses, ItaniumCXXABI's RAUW): there is no C1
       or D1 symbol (function_definition) */
    if (variant == 1 && x.special != entity::SpecialMember::none &&
        !x.inline_ && target_id != pp::PP_DARWIN && target_id != pp::PP_WIN64 &&
        !PP_IS_WASM(target_id) && !with_virtual_bases(e)) {
        int storage = cc::AST_STORAGE_NONE;
        uint32_t linkage_flags = 0;
        symbol_linkage(e, storage, linkage_flags);
        if (storage == cc::AST_STORAGE_STATIC)
            variant = 2;
    }
    /* the table this variant's symbol is kept in, found again for each
       write: what runs below (the type, the mangling) may have the
       analysis add entities, which grows the tables (cover_tables) */
    owned_array<uint32_t, entity_index> *table = &symbols;
    if (x.special != entity::SpecialMember::none && variant == 1)
        table = &complete_symbols;
    if (x.special == entity::SpecialMember::destructor && variant == 0)
        table = &deleting_symbols;
    if ((*table)[e])
        return (*table)[e];
    if (x.kind != entity::Kind::function && x.kind != entity::Kind::variable)
        return fail("an entity that is not a function or variable", at);
    /* [dcl.fct.def.delete]/2: a deleted function is never called in a
       well-formed program (a deleted destructor's object destroyed: the
       analysis does not see each destruction) */
    if (x.kind == entity::Kind::function && x.deleted)
        return fail("a call of a deleted function", at);
    if (x.kind == entity::Kind::variable && x.nonstatic_member)
        return fail("a non-static data member as an object", at);
    cc::ast_qualified_type t = entity_type(e, at);
    if (variant == 2 && with_virtual_bases(e))
        t = structor_type(e, at);
    /* [basic.start.static]/2: an object of static storage duration
       initialized dynamically is written at start-up, so not in read-only
       memory whatever its type's cv-qualifiers; nor is one whose class
       has a destructor that runs, [class.dtor]/5: "const and volatile
       semantics are not applied on an object under destruction"; nor is
       an object with a mutable subobject, [dcl.stc]/8 */
    qualified_type element;
    /* (an array's const is its elements') */
    qualified_type object = x.type;
    while (record(object).kind == type::Kind::array)
        object = record(object).operand;
    if (x.kind == entity::Kind::variable && !x.automatic && x.definition &&
        object.cv().has(cv_const) &&
        (!constant_initializer(x.definition) ||
         element_destructor(x.type, element) || has_mutable_subobject(x.type)))
        t = writable_type(x.type, at);
    owned_buffer name;
    uint32_t s = 0;
    if (x.kind == entity::Kind::variable && x.automatic) {
        spelling(e, name);
        s = cc::ast_builder_symbol(c, cc::AST_SYMBOL_VARIABLE, name.data(),
                                   name.size(), t, cc::AST_STORAGE_AUTO, 0, 1);
        (*table)[e] = s;
        if (is_reference(x.type))
            cc::ast_builder_symbol_debug_kind(c, s,
                                              reference_debug_kind(x.type));
        cc::ast_builder_symbol_debug_type(c, s, debug_type(x.type, at));
        gnu_attributes(e, s);
        return s;
    }
    if (x.details().typeinfo_of) {
        /* [expr.typeid]: the object is the type's type_info; its node's
           type is the entity's, the symbol's is the ABI's */
        (*table)[e] = typeinfo(x.details().typeinfo_of, at);
        return (*table)[e];
    }
    owned_buffer why;
    if (!itanium_symbol_name(analysis, tokens.pp, e, name.get(), variant,
                             why.get())) {
        fail("an entity whose symbol is not mangled", at);
        describe_entity(e, "the mangler does not handle ", why);
        return 0;
    }
    if (x.details().template_parameter_object) {
        (*table)[e] = parameter_object_symbol(e, name, t, at);
        return (*table)[e];
    }
    int kind = cc::AST_SYMBOL_VARIABLE;
    if (x.kind == entity::Kind::function)
        kind = cc::AST_SYMBOL_FUNCTION;
    int storage = cc::AST_STORAGE_NONE;
    uint32_t flags = cc::AST_SYMBOL_FLAG_GLOBAL;
    entity_index function = enclosing_function(e);
    if (function)
        symbol_linkage(function, storage, flags);
    /* [dcl.inline]/6: "A static local variable in an inline function with
       external or module linkage always refers to the same object": a
       static local of a function emitted weak in every translation unit
       is weak too (clang's linkonce_odr) */
    if (function && kind == cc::AST_SYMBOL_VARIABLE &&
        storage == cc::AST_STORAGE_NONE &&
        (flags & cc::AST_SYMBOL_FLAG_LINKONCE))
        flags = cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_LINKONCE |
                cc::AST_SYMBOL_FLAG_WEAK | cc::AST_SYMBOL_FLAG_COMDAT;
    else if (function) {
        /* a local static: [basic.stc.static]/1, its symbol the mangled one
           (codegen writes an assembler name as given) */
        owned_buffer written;
        if (target_id == pp::PP_DARWIN)
            common::buffer_string_append(written.get(), "_");
        common::buffer_append(written.get(), name.data(), name.size());
        owned_buffer identifier;
        spelling(e, identifier);
        /* [basic.stc.thread]: a static local that is thread_local (or C's
           _Thread_local, __thread) has one object per thread, as one of
           namespace scope below */
        uint32_t local_flags = 0;
        if (kind == cc::AST_SYMBOL_VARIABLE && x.c11_thread_local)
            local_flags |= cc::AST_SYMBOL_FLAG_THREAD;
        s = cc::ast_builder_symbol(c, kind, identifier.data(),
                                   identifier.size(), t, cc::AST_STORAGE_STATIC,
                                   local_flags, 1);
        cc::ast_builder_symbol_assembler_name(c, s, written.data(),
                                              written.size());
        cc::ast_builder_symbol_debug_owner(c, s, defining_symbol);
        (*table)[e] = s;
        gnu_attributes(e, s);
        return s;
    }
    if (!function)
        symbol_linkage(e, storage, flags);
    /* [ext:clang_c11_thread_local] thread storage duration, C's
       _Thread_local (accessed directly: no wrapper function) */
    if (x.kind == entity::Kind::variable && x.c11_thread_local)
        flags |= cc::AST_SYMBOL_FLAG_THREAD;
    s = cc::ast_builder_symbol(c, kind, name.data(), name.size(), t, storage,
                               flags, 0);
    (*table)[e] = s;
    if (function && kind == cc::AST_SYMBOL_VARIABLE) {
        /* (an inline function's static local: -g lists it there, by its
           identifier) */
        owned_buffer identifier;
        spelling(e, identifier);
        cc::ast_builder_symbol_debug_name(c, s, identifier.data(),
                                          identifier.size());
        cc::ast_builder_symbol_debug_owner(c, s, defining_symbol);
    }
    qualified_type declared = x.type;
    if (x.kind == entity::Kind::function)
        declared = record(x.type).operand;
    cc::ast_builder_symbol_debug_type(c, s, debug_type(declared, at));
    if (x.kind == entity::Kind::variable && is_reference(x.type))
        cc::ast_builder_symbol_debug_kind(c, s, reference_debug_kind(x.type));
    /* (a member's scope is its class, which entries do not nest in yet) */
    if (x.enclosing && analysis.entity_table[x.enclosing].kind ==
                           entity::Kind::namespace_entity) {
        owned_buffer scope;
        debug_scope(e, scope.get());
        cc::ast_builder_symbol_debug_scope(c, s, scope.data(), scope.size());
    }
    /* -g: a class's member is declared in its class (complete: type()) */
    if (cc::ast_builder_debugging(c) && x.enclosing &&
        analysis.entity_table[x.enclosing].kind == entity::Kind::class_type &&
        analysis.entity_table[x.enclosing].defined)
        cc::ast_builder_symbol_debug_class(
            c, s, type(analysis.entity_table[x.enclosing].type, at));
    if (x.name) {
        owned_buffer identifier;
        if (x.special == entity::SpecialMember::destructor)
            common::buffer_string_append(identifier.get(), "~");
        spelling(e, identifier);
        cc::ast_builder_symbol_debug_name(c, s, identifier.data(),
                                          identifier.size());
    }
    if (x.details().asm_label) {
        /* [ext:gnu_asm_labels] the symbol is the label's characters, as
           written (codegen writes an assembler name as given): the
           characters between each piece's quotes (sema took no escape
           sequence) */
        owned_buffer written, label;
        tokens.spelling(x.details().asm_label, written.get());
        bool inside = false;
        for (size_t i = 0; i < written.size(); i++) {
            if (written.data()[i] == '"')
                inside = !inside;
            else if (inside)
                common::buffer_append(label.get(), written.data() + i, 1);
        }
        cc::ast_builder_symbol_assembler_name(c, s, label.data(), label.size());
    }
    cc::ast_builder_toplevel(c, s);
    gnu_attributes(e, s);
    return s;
}

/* [temp.param]/8: a template parameter object, defined in every
   translation unit that uses it, weak ([impl.clang] linkonce_odr), with its
   constant value */
uint32_t c_lowering::parameter_object_symbol(entity_index e,
                                             const owned_buffer &name,
                                             cc::ast_qualified_type t,
                                             token_index at)
{
    const entity x = analysis.entity_table[e];
    int storage = cc::AST_STORAGE_NONE;
    uint32_t flags = cc::AST_SYMBOL_FLAG_GLOBAL | cc::AST_SYMBOL_FLAG_LINKONCE |
                     cc::AST_SYMBOL_FLAG_WEAK | cc::AST_SYMBOL_FLAG_COMDAT;
    if (x.linkage_of_name == entity::Linkage::internal) {
        storage = cc::AST_STORAGE_STATIC;
        flags = 0;
    }
    uint32_t s = cc::ast_builder_symbol(c, cc::AST_SYMBOL_VARIABLE, name.data(),
                                        name.size(), t, storage, flags, 0);
    /* (before its value, which may name the object itself) */
    symbols[e] = s;
    cc::ast_builder_toplevel(c, s);
    scoped_value<entity_index> data(data_initialized, 0);
    scoped_value<entity_index> complete(vptr_class, 0);
    uint32_t value = expression(x.definition);
    if (!value)
        return fail("a template parameter object whose value is not lowered",
                    at);
    cc::ast_builder_symbol_body(c, s, value);
    cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_DEFINED);
    return s;
}

/* [ext:gnu_attributes] what the entity's GNU attributes ask of its
   symbol, as C's front end gives them */
/* ELF's symbol visibilities (STV_*), as the code generator takes them */
constexpr int stv_default = 0, stv_protected = 3, stv_hidden = 2;

/* STV_* by how restrictive: default, protected, hidden */
static int visibility_rank(int v)
{
    if (v == stv_hidden)
        return 2;
    if (v == stv_protected)
        return 1;
    return 0;
}

static int more_restrictive(int a, int b)
{
    if (visibility_rank(b) > visibility_rank(a))
        return b;
    return a;
}

static int flag_visibility(GnuFlags gnu_flags)
{
    if (gnu_flags.has(GnuFlag::hidden_visibility))
        return stv_hidden;
    if (gnu_flags.has(GnuFlag::default_visibility))
        return stv_default;
    return -1;
}

int c_lowering::attributed_visibility(entity_index k, bool classes) const
{
    for (; k; k = analysis.entity_table[k].enclosing) {
        const entity &x = analysis.entity_table[k];
        if (!classes && x.kind == entity::Kind::class_type)
            continue;
        int v = flag_visibility(x.gnu_flags);
        if (v >= 0)
            return v;
    }
    return -1;
}

int c_lowering::type_visibility(qualified_type t, uint32_t depth) const
{
    /* (a bound on the types inside template arguments of types) */
    if (depth > 8)
        return stv_default;
    const struct type &y = analysis.type_table[t.unqualified()];
    switch (y.kind) {
    case type::Kind::array:
    case type::Kind::pointer:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::atomic:
        return type_visibility(y.operand, depth + 1);
    case type::Kind::pointer_to_member: {
        int v = type_visibility(y.operand, depth + 1);
        if (y.entity)
            v = more_restrictive(
                v, type_visibility(analysis.entity_table[y.entity].type,
                                   depth + 1));
        return v;
    }
    case type::Kind::class_type:
    case type::Kind::enumeration: {
        if (!y.entity)
            return stv_default;
        int v = attributed_visibility(y.entity, true);
        if (v < 0 && (analysis.entity_table[y.entity].gnu_flags &
                      gnu_type_visibility_default))
            v = stv_default;
        /* [impl.clang]: a namespace's type_visibility("default")
           (libc++'s namespace std) is its types' */
        for (entity_index k = analysis.entity_table[y.entity].enclosing;
             v < 0 && k; k = analysis.entity_table[k].enclosing)
            if (analysis.entity_table[k].gnu_flags &
                gnu_type_visibility_default)
                v = stv_default;
        if (v < 0)
            v = default_visibility;
        for (entity_index k = y.entity; k;
             k = analysis.entity_table[k].enclosing)
            v = more_restrictive(v, arguments_visibility(k, depth + 1));
        return v;
    }
    default:
        return stv_default;
    }
}

/* [impl.clang]: an explicitly instantiated or specialized class with an
   explicit visibility (the attribute or type_visibility of its template, or
   its own) takes none from its template arguments' types (clang's
   hasExplicitVisibilityAlready; libc++'s extern template class
   _LIBCPP_EXTERN_TEMPLATE_TYPE_VIS basic_filebuf<char>).  An implicit
   instantiation is still narrowed by them (Box<H> of a hidden H) */
static bool instantiation_visibility_decides(const semantic_analysis &a,
                                             entity_index k)
{
    const entity &x = a.entity_table[k];
    if (x.kind != entity::Kind::class_type)
        return false;
    if (x.details().explicitly_instantiated ==
            entity_details::InstantiationKind::none &&
        !a.is_explicit_specialization(k))
        return false;
    return flag_visibility(x.gnu_flags) >= 0 ||
           x.gnu_flags.any(gnu_type_visibility_default);
}

int c_lowering::arguments_visibility(entity_index k, uint32_t depth) const
{
    int v = stv_default;
    if (!analysis.entity_table[k].instantiation ||
        instantiation_visibility_decides(analysis, k))
        return v;
    uint32_t count = analysis.specialization_argument_count(k);
    for (uint32_t i = 0; i < count; i++)
        if (analysis.specialization_argument_is_type(k, i))
            v = more_restrictive(
                v,
                type_visibility(analysis.specialization_argument(k, i), depth));
    return v;
}

void c_lowering::symbol_visibility(entity_index e, uint32_t s)
{
    const entity &x = analysis.entity_table[e];
    /* [ext:gnu_attributes] [impl.clang]: the declaration's own
       visibility attribute decides */
    int v = flag_visibility(x.gnu_flags);
    /* [ext:gnu_attributes] [impl.clang]: an explicit instantiation's own
       visibility("default") (libc++'s extern template
       _LIBCPP_EXPORTED_FROM_ABI of a hidden function template) is over the
       template's, which instantiating the definition merges back in */
    if (x.gnu_flags.has(GnuFlag::default_visibility) &&
        x.gnu_flags.has(GnuFlag::hidden_visibility) &&
        x.details().explicitly_instantiated !=
            entity_details::InstantiationKind::none)
        v = stv_default;
    bool decided = v >= 0;
    if (!decided) {
        /* -fvisibility-inlines-hidden: an inline function is hidden; a
           member function whatever its class says, one at namespace
           scope unless its namespace has a visibility attribute */
        bool member = x.enclosing && analysis.entity_table[x.enclosing].kind ==
                                         entity::Kind::class_type;
        /* [impl.clang]: a member of an explicitly instantiated class
           specialization whose class has a visibility attribute (the
           template's or the instantiation's) keeps it, inline or not */
        /* (a member template's specialization is not the class's to
           instantiate, [temp.explicit]/10: x.instantiation) */
        bool explicit_class = member && !x.implicit && !x.instantiation &&
                              analysis.entity_table[x.enclosing]
                                      .details()
                                      .explicitly_instantiated !=
                                  entity_details::InstantiationKind::none &&
                              attributed_visibility(x.enclosing, true) >= 0;
        /* [impl.clang]: not an inline gnu_inline function (glibc's
           <ctype.h> at -O): its symbol is the external definition's */
        bool gnu_inline = x.gnu_flags.has(GnuFlag::inline_definition);
        if (inlines_hidden && x.kind == entity::Kind::function && x.inline_ &&
            !x.inline_for_linkage && !explicit_class && !gnu_inline) {
            if (!member)
                v = attributed_visibility(x.enclosing, false);
            if (v < 0)
                v = stv_hidden;
        } else {
            v = attributed_visibility(x.enclosing, true);
        }
        decided = v >= 0;
        if (!decided)
            v = default_visibility;
        /* a specialization's (and a member of one's) is no wider than
           its template arguments' types' */
        for (entity_index k = e; k; k = analysis.entity_table[k].enclosing) {
            int narrowed = more_restrictive(v, arguments_visibility(k, 0));
            if (narrowed != v)
                decided = true;
            v = narrowed;
        }
    }
    if (!decided)
        return;
    if (v == stv_hidden)
        cc::ast_builder_symbol_visibility(c, s, "hidden", 6);
    else if (v == stv_protected)
        cc::ast_builder_symbol_visibility(c, s, "protected", 9);
    else
        cc::ast_builder_symbol_visibility(c, s, "default", 7);
}

void c_lowering::class_symbol_visibility(type_index t, uint32_t s)
{
    int v = type_visibility(qualified_type::make(t, cv_none), 0);
    if (v == default_visibility &&
        !(analysis.type_table[t].kind == type::Kind::class_type &&
          analysis.type_table[t].entity &&
          (attributed_visibility(analysis.type_table[t].entity, true) >= 0 ||
           (analysis.entity_table[analysis.type_table[t].entity].gnu_flags &
            gnu_type_visibility_default))))
        return;
    if (v == stv_hidden)
        cc::ast_builder_symbol_visibility(c, s, "hidden", 6);
    else if (v == stv_protected)
        cc::ast_builder_symbol_visibility(c, s, "protected", 9);
    else
        cc::ast_builder_symbol_visibility(c, s, "default", 7);
}

void c_lowering::gnu_attributes(entity_index e, uint32_t s)
{
    const entity &x = analysis.entity_table[e];
    uint32_t flags = 0;
    if (x.gnu_flags.has(GnuFlag::noinline))
        flags |= cc::AST_SYMBOL_FLAG_NOINLINE;
    if (x.gnu_flags.has(GnuFlag::always_inline))
        flags |= cc::AST_SYMBOL_FLAG_ALWAYS_INLINE;
    if (x.gnu_flags.has(GnuFlag::noreturn))
        flags |= cc::AST_SYMBOL_FLAG_NORETURN;
    /* [except.spec]/1-2: no exception leaves a non-throwing function (one that reaches it there
       calls std::terminate, [except.terminate]/1): its calls need no landing pad, as clang's
       nounwind */
    if (x.kind == entity::Kind::function && record(x.type).non_throwing)
        flags |= cc::AST_SYMBOL_FLAG_NOTHROW;
    /* a weak definition may be replaced at link time, an inline one too:
       a call to it stays a call, as clang's */
    if (x.gnu_flags.has(GnuFlag::weak))
        flags |= cc::AST_SYMBOL_FLAG_WEAK | cc::AST_SYMBOL_FLAG_NOINLINE;
    /* an inline gnu_inline function: C's GNU extern inline, which the
       code generator inlines and never emits */
    if (x.gnu_flags.has(GnuFlag::inline_definition) && x.inline_)
        flags |= cc::AST_SYMBOL_FLAG_GNU_INLINE;
    if (flags)
        cc::ast_builder_symbol_flags_add(c, s, flags);
    if (x.gnu_flags.has(GnuFlag::preserve_all))
        cc::ast_builder_symbol_preserve(c, s, AST_PRESERVE_ALL);
    else if (x.gnu_flags.has(GnuFlag::preserve_most))
        cc::ast_builder_symbol_preserve(c, s, AST_PRESERVE_MOST);
    if (x.gnu_flags.has(GnuFlag::used))
        cc::ast_builder_symbol_keep(c, s);
    /* [depr.static.constexpr]/1 [impl.clang]: the redundant redeclaration of
       an inline member at namespace scope is a definition clang emits
       whether used or not, internal in an unnamed namespace */
    if (x.kind == entity::Kind::variable &&
        x.linkage_of_name == entity::Linkage::internal)
        for (entity_index member : analysis.weak_static_members)
            if (member == e)
                cc::ast_builder_symbol_keep(c, s);
    /* [ext:gnu_attributes] constructor and destructor: an entry of the
       program's .init_array or .fini_array, ordered by the priority, where
       the function is defined; it is emitted though nothing refers to it */
    if ((x.gnu_flags & (GnuFlag::constructor | GnuFlag::destructor)) &&
        x.defined) {
        if (x.gnu_flags.has(GnuFlag::constructor))
            cc::ast_builder_symbol_constructor(c, s);
        else
            cc::ast_builder_symbol_destructor(c, s);
        if (x.details().gnu_priority)
            cc::ast_builder_symbol_priority(c, s, x.details().gnu_priority);
        cc::ast_builder_symbol_keep(c, s);
    }
    /* cleanup: the function of a local variable, called with its address
       when it goes out of scope (C's code generator does it at each way
       out of the scope) */
    if (x.gnu_flags.has(GnuFlag::cleanup)) {
        uint32_t function = symbol(x.details().gnu_cleanup, 0);
        if (function)
            cc::ast_builder_symbol_cleanup(c, s, function);
    }
    symbol_visibility(e, s);
    if (x.details().section) {
        /* the string-literal's characters between its quotes (sema took
           one with no escape sequence) */
        owned_buffer written;
        tokens.spelling(x.details().section, written.get());
        cc::ast_builder_symbol_section(c, s, written.data() + 1,
                                       written.size() - 2);
    }
    if (x.kind == entity::Kind::variable && x.details().alignment)
        cc::ast_builder_symbol_align(c, s, x.details().alignment);
}

/* [abi:mangling-special-ctor-dtor]: an inline constructor or destructor
   is emitted as its base object variant alone, which its calls use (clang
   makes the complete object one an alias of it); another's calls use the
   complete object variant */
uint32_t c_lowering::special_callee(entity_index e, token_index at)
{
    int variant = 1;
    const entity &x = analysis.entity_table[e];
    /* (an abstract class is constructed and destroyed as a base subobject
       alone, and clang makes no complete object variant of it) */
    bool abstract =
        x.special != entity::SpecialMember::none &&
        analysis.abstract_class(analysis.entity_table[x.enclosing].type);
    if ((x.inline_ || abstract) && !with_virtual_bases(e))
        variant = 2;
    uint32_t s = symbol(e, at, variant);
    if (s)
        cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_USED);
    return s;
}

/* whether e is a trivial default constructor, an entity only for its access
   (X() = default that is not public): [class.default.ctor]/3, it performs
   nothing, so nothing calls it and, as clang, no code is made for it */
bool c_lowering::trivial_default_constructor_entity(entity_index e) const
{
    const entity &x = analysis.entity_table[e];
    if (x.special != entity::SpecialMember::constructor || !x.implicit ||
        analysis.type_table[x.type.unqualified()].parameter_count)
        return false;
    bool known = true;
    return analysis.trivial_default_constructor(x.enclosing, known) && known;
}

uint32_t c_lowering::special_call(entity_index e, uint32_t object,
                                  checked_span<const uint32_t> arguments,
                                  token_index at, uint32_t vtt_argument)
{
    if (object && !vtt_argument && trivial_default_constructor_entity(e))
        return cast(object, void_type, cc::AST_CAST_VOID);
    uint32_t s = 0;
    cc::ast_qualified_type f = 0;
    if (vtt_argument) {
        /* the base object variant, given its sub-VTT */
        s = symbol(e, at, 2);
        if (s)
            cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_USED);
        f = structor_type(e, at);
    } else {
        s = special_callee(e, at);
        f = entity_type(e, at);
    }
    if (!s || !object)
        return 0;
    note_call_may_throw(e, analysis.entity_table[e].type);
    uint32_t callee = cast(make(cc::AST_NODE_VARIABLE, f, s, 0, 0, 0, 0),
                           pointer_to(f), cc::AST_CAST_FUNCTION_DECAY);
    owned_array<uint32_t> all;
    all.append(object);
    if (vtt_argument)
        all.append(vtt_argument);
    for (uint32_t argument : arguments)
        all.append(argument);
    uint32_t n = static_cast<uint32_t>(all.size());
    uint32_t made = make(cc::AST_NODE_CALL, void_type, callee,
                         cc::ast_builder_list(c, all.data(), n), n, 0, 0);
    psabi_constructor_call(at, made);
    return made;
}

} // namespace cplusplus::lowering
