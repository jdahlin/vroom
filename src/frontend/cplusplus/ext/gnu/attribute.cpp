/*
 * attribute.cpp: [ext:gnu_attributes] GCC's attribute syntax (GCC manual
 * 6.39, Attribute Syntax), which clang accepts as GCC does:
 *
 *     gnu-attribute-specifier:
 *         __attribute__ ( ( gnu-attribute-list ) )
 *
 *     gnu-attribute-specifier-seq:
 *         gnu-attribute-specifier-seq_opt gnu-attribute-specifier
 *
 *     gnu-attribute-list:
 *         gnu-attribute_opt
 *         gnu-attribute-list , gnu-attribute_opt
 *
 *     gnu-attribute:
 *         identifier
 *         identifier ( gnu-attribute-arguments_opt )
 *
 *     gnu-attribute-arguments:
 *         identifier
 *         identifier , expression-list
 *         expression-list
 *
 * An attribute's identifier may be a keyword, as an attribute-token's
 * ([dcl.attr.grammar]/5).  Where it goes:
 *
 *     attribute-specifier:
 *         gnu-attribute-specifier
 *
 *     decl-specifier:
 *         gnu-attribute-specifier
 *
 *     declarator:
 *         ptr-declarator gnu-attribute-specifier-seq
 *         noptr-declarator parameters-and-qualifiers trailing-return-type gnu-attribute-specifier-seq
 *
 *     named-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt identifier gnu-attribute-specifier-seq { namespace-body }
 *
 *     unnamed-namespace-definition:
 *         inline_opt namespace attribute-specifier-seq_opt gnu-attribute-specifier-seq { namespace-body }
 *
 * "An attribute specifier list may appear as part of a struct, union or
 * enum specifier", "immediately before a declarator", "immediately before
 * the comma, = or semicolon terminating the declaration of an identifier
 * other than a function definition", and among the declaration specifiers.
 * The places the standard has for an attribute-specifier-seq take this
 * one too (at_attribute_specifier); the others are entered from their
 * production: gnu_attributes_after_declarator, decl_specifier_seq,
 * namespace_definition.
 *
 * ("The parameters ... can be: an identifier ... ; an identifier followed
 * by a comma and a non-empty comma-separated list of expressions ... ; a
 * possibly empty comma-separated list of expressions.")  What an attribute
 * means, and which of them it takes, is not grammar.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

bool parser::at_gnu_attribute(unsigned ahead)
{
    /* [ext:microsoft_declspec] clang takes __declspec where an
       attribute-specifier goes */
    extension_keyword k = extension_keyword_of(peek(ahead));
    return k == extension_keyword::attribute ||
           k == extension_keyword::declspec;
}

node_index parser::gnu_attribute_specifier()
{
    if (at(extension_keyword::declspec))
        return microsoft_declspec();
    size_t mark = begin_node();
    token_index first = position;
    bool ignored = at_ignored_gnu_attribute_specifier();
    add_token(); /* __attribute__ */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS) ||
        !accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'((' after __attribute__", "ext.gnu");
    size_t list_mark = begin_node();
    token_index list_first = position;
    unsigned count = 0;
    for (;;) {
        if (at_attribute_identifier()) {
            gnu_attribute();
            if (failed())
                return 0;
        } else if (!at(preprocessing_op_or_punc::COMMA) &&
                   !at(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
            return expected("an attribute", "ext.gnu");
        }
        count++;
        if (!accept(preprocessing_op_or_punc::COMMA))
            break;
    }
    if (count > 1)
        finish_node(syntax_kind::gnu_attribute_list, list_mark, list_first);
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS) ||
        !accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("'))' to end the attribute-specifier", "ext.gnu");
    if (ignored) {
        /* (attribute-specifier.cpp) */
        pending.resize(mark);
        return 0;
    }
    return finish_node(syntax_kind::gnu_attribute_specifier, mark, first);
}

/*
 * [ext:gnu_attributes]
 *
 *     gnu-attribute:
 *         identifier
 *         identifier ( gnu-attribute-arguments_opt )
 *
 * An identifier alone is its token in the list; with arguments it is a node.
 */
node_index parser::gnu_attribute()
{
    size_t mark = begin_node();
    token_index first = position;
    bool availability = at_availability();
    add_token();
    if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return 0;
    add_token();
    flag_set greater(greater_is_operator, true);
    bool more =
        !availability && !at(preprocessing_op_or_punc::RIGHT_PARENTHESIS);
    if (availability) {
        clang_availability_arguments();
        if (failed())
            return 0;
    }
    if (more && at_attribute_identifier() &&
        (at(preprocessing_op_or_punc::COMMA, 1) ||
         at(preprocessing_op_or_punc::RIGHT_PARENTHESIS, 1))) {
        add_token();
        more = accept(preprocessing_op_or_punc::COMMA);
    }
    if (more) {
        expression_list();
        if (failed())
            return 0;
    }
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to end the attribute's parameters", "ext.gnu");
    return finish_node(syntax_kind::gnu_attribute, mark, first);
}

/*
 * [ext:gnu_attributes] [dcl.attr.grammar]/6: "For an attribute-token
 * (including an attribute-scoped-token) not specified in this document, the
 * behavior is implementation-defined": GCC and clang give gnu::NAME (and
 * __gnu__::NAME) the meaning of __attribute__((NAME)).  An
 * attribute-specifier with such a token that changes what vcc generates is
 * parsed as a gnu-attribute-specifier, so that it has that meaning wherever
 * the __attribute__ form does:
 *
 *     gnu-attribute-specifier:
 *         [ [ attribute-using-prefix_opt gnu-scoped-attribute-list ] ]
 *
 *     gnu-scoped-attribute-list:
 *         gnu-scoped-attribute_opt
 *         gnu-scoped-attribute-list , gnu-scoped-attribute_opt
 *
 *     gnu-scoped-attribute:
 *         attribute
 *         attribute-namespace :: gnu-attribute
 *         gnu-attribute
 *
 * gnu-attribute alone is the form under the prefix "using gnu :"
 * ([dcl.attr.grammar]/3), attribute the others of the list.  The attributes
 * that change nothing (attribute_without_effect, noreturn) and the
 * statements' (fallthrough, musttail) do not make a specifier one: the
 * standard syntax's rules have them.
 */
bool parser::at_gnu_scoped_attributes()
{
    if (!at(preprocessing_op_or_punc::LEFT_BRACKET) ||
        !at(preprocessing_op_or_punc::LEFT_BRACKET, 1))
        return false;
    unsigned i = 2;
    bool prefix = false;
    if (at(standard_keyword::using_, i)) {
        prefix = is_gnu_namespace(i + 1);
        if (!prefix)
            return false;
        i += 3; /* using gnu : */
    }
    while (at_attribute_identifier(i)) {
        bool gnu = prefix;
        if (at(preprocessing_op_or_punc::COLON_COLON, i + 1)) {
            gnu = has_gnu_meaning(i, i + 2);
            i += 2;
        }
        if (gnu && gnu_attribute_has_effect(i))
            return true;
        i++;
        if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS, i))
            i += group_end(i) - i;
        if (!at(preprocessing_op_or_punc::COMMA, i))
            return false;
        while (at(preprocessing_op_or_punc::COMMA, i))
            i++;
    }
    return false;
}

node_index parser::gnu_scoped_attribute_specifier()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* [ */
    add_token(); /* [ */
    bool prefix = at(standard_keyword::using_);
    if (prefix) {
        size_t prefix_mark = begin_node();
        token_index prefix_first = position;
        add_token();
        add_token();
        if (!accept(preprocessing_op_or_punc::COLON))
            return expected("':' after the attribute-namespace",
                            "dcl.attr.grammar");
        finish_node(syntax_kind::attribute_using_prefix, prefix_mark,
                    prefix_first);
    }
    attribute_facts facts;
    for (;;) {
        if (at_attribute_identifier()) {
            bool scoped = at(preprocessing_op_or_punc::COLON_COLON, 1);
            unsigned name = 0;
            if (scoped)
                name = 2;
            bool gnu = prefix && !scoped;
            if (scoped)
                gnu = has_gnu_meaning(0, name);
            if (gnu && at_attribute_identifier(name) &&
                gnu_attribute_known(name)) {
                if (scoped) {
                    add_token();
                    add_token();
                }
                gnu_attribute();
            } else {
                attribute(prefix, facts);
            }
            if (failed())
                return 0;
        } else if (!at(preprocessing_op_or_punc::COMMA) &&
                   !at(preprocessing_op_or_punc::RIGHT_BRACKET)) {
            return expected("an attribute", "dcl.attr.grammar");
        }
        if (!accept(preprocessing_op_or_punc::COMMA))
            break;
    }
    if (!accept(preprocessing_op_or_punc::RIGHT_BRACKET) ||
        !accept(preprocessing_op_or_punc::RIGHT_BRACKET))
        return expected("']]' to end the attribute-specifier",
                        "dcl.attr.grammar");
    return finish_node(syntax_kind::gnu_attribute_specifier, mark, first);
}

/*
 * [ext:microsoft_declspec]
 *
 *     microsoft-declspec:
 *         __declspec ( gnu-attribute-list )
 *     attribute-specifier:
 *         microsoft-declspec
 *     decl-specifier:
 *         microsoft-declspec
 *
 * clang's ParseMicrosoftDeclSpecs: the attributes are separated by white
 * space (commas are skipped); each is an identifier, with an
 * expression-list in parentheses.  The node is a gnu-attribute-specifier
 * whose first token is the keyword __declspec (extension_keyword::declspec),
 * so the analysis of the attributes (gnu_attribute_rules) is shared.
 */
node_index parser::microsoft_declspec()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* __declspec */
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after __declspec", "ext.gnu");
    while (!at(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        if (accept(preprocessing_op_or_punc::COMMA))
            continue;
        if (!at_attribute_identifier())
            return expected("an attribute", "ext.gnu");
        size_t attribute_mark = begin_node();
        token_index attribute_first = position;
        add_token();
        if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
            add_token();
            flag_set greater(greater_is_operator, true);
            if (!at(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
                expression_list();
                if (failed())
                    return 0;
            }
            if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
                return expected("')' to end the attribute's parameters",
                                "ext.gnu");
            finish_node(syntax_kind::gnu_attribute, attribute_mark,
                        attribute_first);
        }
    }
    add_token(); /* ) */
    return finish_node(syntax_kind::gnu_attribute_specifier, mark, first);
}

/* attribute-specifier ... in the places only GCC's syntax has: 0 when
   there is none */
node_index parser::gnu_attributes_opt()
{
    node_index last = 0;
    while (at_gnu_attribute()) {
        last = gnu_attribute_specifier();
        if (failed())
            return 0;
    }
    return last;
}

VPRIV bool has_gnu_attribute(const syntax_tree &tree, node_index n)
{
    if (tree[n].kind == syntax_kind::gnu_attribute_specifier)
        return true;
    if (tree[n].kind != syntax_kind::attribute_specifier_seq)
        return false;
    for (uint32_t i = 0; i < tree[n].child_count; i++) {
        syntax_child c = tree.children(n)[i];
        if (!c.is_token() &&
            tree[c.node()].kind == syntax_kind::gnu_attribute_specifier)
            return true;
    }
    return false;
}

VPRIV bool only_gnu_attributes(const syntax_tree &tree, node_index n)
{
    if (tree[n].kind == syntax_kind::gnu_attribute_specifier)
        return true;
    if (tree[n].kind != syntax_kind::attribute_specifier_seq)
        return false;
    for (uint32_t i = 0; i < tree[n].child_count; i++) {
        syntax_child c = tree.children(n)[i];
        if (c.is_token() ||
            tree[c.node()].kind != syntax_kind::gnu_attribute_specifier)
            return false;
    }
    return true;
}

/* ---- semantic analysis ---------------------------------------------- */

/* GCC manual 6.33 Declaring Attributes of Functions, 6.34 Specifying
   Attributes of Variables: the attributes analysis has rules for, by
   spelling (each also as __name__) */
struct gnu_attribute_rule {
    const char *name;
    GnuFlags flag;
    /* what it may appertain to (any: not checked yet) */
    AttributeSubjects subjects = AttributeSubjects::any();
};

static const gnu_attribute_rule gnu_attribute_rules[] = {
    /* "noinline: This function attribute prevents a function from being
       considered for inlining."  noipa: "Disable interprocedural
       optimizations between the function with this attribute and its
       callers, as if the body of the function is not available when
       optimizing callers and the callers are unavailable when optimizing
       the body" (no inlining, which is the one vcc does) */
    {"noinline", GnuFlag::noinline},
    {"noipa", GnuFlag::noinline},
    /* [ext:gnu_attributes] "preserve_most: On X86-64 and AArch64
       targets, this attribute changes the calling convention of a function"
       (the callee keeps more registers; preserve_all the vector ones too) */
    {"preserve_most", GnuFlag::preserve_most},
    {"preserve_all", GnuFlag::preserve_all},
    /* "always_inline: Generally, functions are not inlined unless
       optimization is specified.  For functions declared inline, this
       attribute inlines the function independent of any restrictions" */
    {"always_inline", GnuFlag::always_inline},
    /* "gnu_inline: ... the definition is used only for inlining" (in C++
       whether or not it is declared extern; sema.h) */
    {"gnu_inline", GnuFlag::inline_definition},
    /* "noreturn: ... cannot return" */
    {"noreturn", GnuFlag::noreturn},
    /* "weak: The weak attribute causes a declaration of an external symbol
       to be emitted as a weak symbol rather than a global." */
    {"weak", GnuFlag::weak},
    /* "used: This attribute, attached to a function, means that code must
       be emitted for the function even if it appears that the function is
       not referenced." */
    {"used", GnuFlag::used},
    /* "retain: This attribute, attached to a function or variable, prevents
       the linker from garbage-collecting its section." */
    {"retain", {}},
    /* "optnone: Clang's attribute disabling optimization for a function." */
    {"optnone", {}},
    /* "section ("section-name"): Normally, the compiler places the code it
       generates in the text section.  Sometimes, however, you need
       additional sections" (its argument is taken below) */
    {"section", GnuFlag::section,
     AttributeSubject::function | AttributeSubject::variable},
    /* "packed: The packed attribute specifies that a structure member
       should have the smallest possible alignment—one bit for a bit-field
       and one byte otherwise, unless a larger value is specified with the
       aligned attribute." (ignored elsewhere, clang's warning) */
    {"packed", GnuFlag::packed,
     AttributeSubject::class_ | AttributeSubject::enumeration |
         AttributeSubject::data_member},
    /* clang: "enum_extensibility: ... whether an enum is open or closed",
       flag_enum: "the enumerators are flags": read for diagnostics only */
    {"enum_extensibility", {}, AttributeSubject::enumeration},
    {"flag_enum", {}, AttributeSubject::enumeration},
    /* "visibility (visibility_type)": "default" only, the visibility
       vcc's symbols have; clang's type_visibility the same for a type's
       vague linkage (libc++'s namespace std) */
    {"visibility", GnuFlag::default_visibility},
    {"type_visibility", GnuFlag::default_visibility},
    /* clang: "abi_tag ("tag", ...): The abi_tag attribute can be applied to
       a function, variable, class or inline namespace declaration to
       modify the mangled name of the entity" (one tag, on a function or
       variable, here) */
    {"abi_tag", GnuFlag::abi_tag},
    /* clang: "exclude_from_explicit_instantiation: ... a member of a class
       template is not part of an explicit instantiation of that class
       template" */
    {"exclude_from_explicit_instantiation",
     GnuFlag::exclude_from_explicit_instantiation},
    /* clang's using_if_exists: a using-declarator whose name is not
       found declares nothing */
    {"using_if_exists", GnuFlag::using_if_exists},
    /* "constructor", "constructor (priority)", "destructor",
       "destructor (priority)": "The constructor attribute causes the
       function to be called automatically before execution enters main ().
       Similarly, the destructor attribute causes the function to be called
       automatically after main () completes or exit () is called."  "You
       may provide an optional integer priority to control the order in
       which constructor and destructor functions are run.  A constructor
       with a smaller priority number runs before a constructor with a
       larger priority number; the opposite relationship holds for
       destructors." (below) */
    {"constructor", GnuFlag::constructor},
    {"destructor", GnuFlag::destructor},
    /* "cleanup (cleanup_function)": "The cleanup attribute runs a function
       when the variable goes out of scope.  This attribute can only be
       applied to auto function scope variables ... The function must take
       one parameter, a pointer to a type compatible with the variable."
       (below) */
    {"cleanup", GnuFlag::cleanup},
    /* "init_priority (priority)": the order of the dynamic initialization of
       namespace-scope objects (the priority is gnu_priority) */
    {"init_priority", {}},
    /* "aligned (alignment)" (below) */
    {"aligned", GnuFlag::aligned},
    /* "mode (mode)": the size of the type of a typedef or variable by the
       name of a machine mode (below) */
    {"mode", GnuFlag::mode},
    /* "vector_size (bytes)": the type of a typedef or variable is a vector
       of its type's elements (gnu_vector_type) */
    {"vector_size", GnuFlag::vector_size},
    /* the attributes that change no code vcc generates: they say what a
       function or variable does (const, pure, nothrow, leaf, malloc,
       returns_nonnull, nonnull, format, format_arg, alloc_size,
       alloc_align), ask for a diagnostic (unused, maybe_unused,
       warn_unused_result, deprecated, sentinel), or name an optimization
       vcc does not do (noclone, cold, hot, flatten, no_icf, no_reorder,
       artificial, no_instrument_function), or ask for an instrumentation vcc does not
       add (no_sanitize("cfi"): libc++'s _LIBCPP_NO_CFI) */
    /* "may_alias: Accesses through pointers to types with this attribute
       are not subject to type-based alias analysis, but are instead
       assumed to be able to alias any other type of objects" (vcc does no
       type-based alias analysis); "nonstring: ... an object or member
       declaration with type array of char, signed char, or unsigned char,
       or pointer to such a type is intended to store character arrays that
       do not necessarily contain a terminating NUL" (a diagnostic's
       hint) */
    /* clang's nodebug (no debug information for a function: vcc's -g
       tables are by line), min_vector_width(N) (the widest vector the
       function uses: an optimization hint) and GCC's target("features")
       (<immintrin.h>'s intrinsics: the features the function's
       instructions need, which -m options of the compilation give) */
    /* [ext:microsoft_declspec] __declspec's dllexport: on clang's target
       (-triple aarch64-unknown-linux-gnu) "__declspec attribute
       'dllexport' is not supported" (-Wignored-attributes), accepted with
       no effect (dllimport has one: a variable it declares without an
       initializer is not a definition, gnu_dllimport); novtable (no vtable stores in an abstract
       class's constructors), restrict and noalias (results or accesses
       that do not alias) and allocator change no code vcc generates */
    {"dllexport", {}},
    {"dllimport", GnuFlag::dllimport},
    {"novtable", {}},
    {"restrict", {}},
    {"noalias", {}},
    {"allocator", {}},
    {"nodebug", {}},
    /* [ext.clang] "preferred_type (type): the type a bit-field's value is
       shown as by a debugger" (LLVM's bit-fields of enum or bool): debug
       information only, nothing for analysis */
    {"preferred_type", {}},
    {"min_vector_width", {}},
    {"target", {}},
    {"may_alias", {}},
    {"nonstring", {}},
    {"unused", {}},
    {"maybe_unused", {}},
    {"noclone", {}},
    {"const", {}},
    {"pure", {}},
    {"nothrow", GnuFlag::nothrow},
    {"leaf", {}},
    {"cold", {}},
    {"hot", {}},
    {"malloc", {}},
    {"returns_nonnull", {}},
    {"nonnull", GnuFlag::nonnull},
    {"format", {}},
    {"format_arg", {}},
    {"alloc_size", {}},
    {"alloc_align", {}},
    /* assume_aligned(alignment), a hint about a returned pointer vcc does
       not use (below); tls_model("..."), a choice among access sequences
       for a thread-local variable, of which vcc keeps its own (V8's
       cppgc allocation functions and g_current_isolate_) */
    {"assume_aligned", {}},
    {"tls_model", {}},
    {"warn_unused_result", {}},
    {"deprecated", {}},
    /* clang's unavailable("message"): a use is an error (unavailable_use) */
    {"unavailable", GnuFlag::unavailable},
    {"sentinel", {}},
    {"flatten", {}},
    /* clang's not_tail_called: calls of the function are not made as tail
       calls, which a backtrace sees and the program does not
       (partition_alloc's crash reporting functions) */
    {"not_tail_called", {}},
    {"no_icf", {}},
    {"no_reorder", {}},
    {"artificial", {}},
    {"no_instrument_function", {}},
    {"no_profile_instrument_function", {}},
    {"no_sanitize", {}},
    {"no_sanitize_address", {}},
    {"no_sanitize_memory", {}},
    {"no_sanitize_thread", {}},
    /* (only a stack trace could tell a tail call from a call) */
    {"disable_tail_calls", {}},
    /* clang's noescape: a pointer parameter does not escape the call
       (libc++'s _LIBCPP_NOESCAPE), a promise vcc does not use */
    {"noescape", {}},
    /* clang's availability(PLATFORM, introduced = V, ...): a diagnostic
       when the deployment target is older (libc++'s
       _LIBCPP_INTRODUCED_IN_LLVM_N_ATTRIBUTE) */
    {"availability", {}},
    /* clang's swift_attr("..."): an annotation for Swift's importer (the
       SDK's __swift_nonisolated_unsafe) */
    {"swift_attr", {}},
    /* clang's overloadable, pass_object_size and pass_dynamic_object_size
       (glibc _FORTIFY_SOURCE=2): overloadable allows C overloading (no-op in
       C++); pass_[dynamic_]object_size passes hidden object-size info for
       __builtin_object_size (no-op without fortify lowering) */
    {"overloadable", GnuFlag::overloadable},
    {"pass_object_size", {}},
    {"pass_dynamic_object_size", {}},
    /* clang's diagnose_if(condition, message, "warning" | "error"): a
       diagnostic at a call where the condition holds (libc++'s
       _LIBCPP_DIAGNOSE_WARNING and _LIBCPP_CHECK_*_MEMORY_ORDER), analysed
       and evaluated at the calls (diagnose-if.cpp) */
    {"diagnose_if", GnuFlag::diagnose_if},
    /* clang's thread-safety attributes (libc++'s _LIBCPP_CAPABILITY,
       _LIBCPP_ACQUIRE_CAPABILITY, ...): arguments are expressions naming
       members or this, or a string; checked only under -Wthread-safety,
       which vcc does not do */
    {"capability", {}},
    {"lockable", {}},
    {"scoped_lockable", {}},
    {"acquire_capability", {}},
    {"acquire_shared_capability", {}},
    {"release_capability", {}},
    {"release_shared_capability", {}},
    {"release_generic_capability", {}},
    {"try_acquire_capability", {}},
    {"try_acquire_shared_capability", {}},
    {"requires_capability", {}},
    {"requires_shared_capability", {}},
    {"no_thread_safety_analysis", {}},
    {"guarded_by", {}},
    {"pt_guarded_by", {}},
    {"guarded_var", {}},
    {"pt_guarded_var", {}},
    {"acquired_before", {}},
    {"acquired_after", {}},
    {"locks_excluded", {}},
    {"assert_capability", {}},
    {"assert_shared_capability", {}},
    {"exclusive_lock_function", {}},
    {"shared_lock_function", {}},
    {"unlock_function", {}},
    {"exclusive_trylock_function", {}},
    {"shared_trylock_function", {}},
    {"exclusive_locks_required", {}},
    {"shared_locks_required", {}},
    {"lock_returned", {}},
    {"assert_exclusive_lock", {}},
    {"assert_shared_lock", {}},
    /* [ext:gnu_attributes] x86's interrupt and no_caller_saved_registers:
       on clang's target (-triple aarch64-unknown-linux-gnu) "unknown
       attribute 'interrupt' ignored" (-Wunknown-attributes), accepted with
       no effect */
    {"interrupt", {}},
    {"no_caller_saved_registers", {}},
    /* [ext:gnu_attributes] attributes clang accepts and that change no code
       vcc generates: optnone (no optimization), the consumed analysis
       (consumable, callable_when, param_typestate, test_typestate),
       reentrant_capability (thread-safety analysis) and preferred_type (a
       debugger's hint for a bit-field).  Not yet: set_typestate and
       return_typestate (an argument count and kind to check),
       pass_object_size */
    {"optnone", {}},
    /* clang's minsize: optimize the function for size (LLVM's
       LLVM_ATTRIBUTE_MINSIZE), a hint with no effect on meaning */
    {"minsize", {}},
    {"consumable", {}},
    {"callable_when", {}},
    {"param_typestate", {}},
    {"test_typestate", {}},
    {"reentrant_capability", {}},
    /* clang's hints and diagnostics-only attributes: accepted with no
       effect on what vcc analyses or generates (subject and arguments
       unchecked).  Those that change a type, linkage, layout or the
       calling convention (address_space, matrix_type, uuid, trivial_abi,
       stdcall, ...) stay refused: ignoring them would give wrong code */
    {"consumable_auto_cast_state", {}},
    {"set_typestate", {}},
    {"callback", {}},
    {"speculative_load_hardening", {}},
    {"no_speculative_load_hardening", {}},
    {"no_split_stack", {}},
    {"cfi_canonical_jump_table", {}},
    {"malloc_span", {}},
    {"noderef", {}},
    {"reinitializes", {}},
    {"modular_format", {}},
    {"cf_returns_retained", {}},
    {"cf_consumed", {}},
    /* clang's require_constant_initialization: "This attribute specifies
       that the variable to which it is attached is intended to have a
       constant initializer" (constinit's rule, as the declarator's) */
    {"require_constant_initialization",
     GnuFlag::require_constant_initialization},
    /* clang's enable_if(condition, message) (below) */
    {"enable_if", GnuFlag::enable_if},
};

/* [ext:microsoft_declspec] the attributes only __declspec has: on clang's
   target (-triple aarch64-unknown-linux-gnu) align(N) is aligned's, and
   empty_bases and layout_version are accepted with no effect on what vcc
   generates (selectany and code_seg have rules of their own to check) */
static const gnu_attribute_rule microsoft_declspec_rules[] = {
    {"align", GnuFlag::aligned},
    {"empty_bases", {}},
    {"layout_version", {}},
};

/* the rule of an attribute's spelling, nullptr if analysis has none */
static const gnu_attribute_rule *gnu_attribute_rule_of(const char *name,
                                                       size_t length)
{
    /* "You may optionally specify attribute names with __ preceding and
       following the name." */
    if (length > 4 && name[0] == '_' && name[1] == '_' &&
        name[length - 1] == '_' && name[length - 2] == '_') {
        name += 2;
        length -= 4;
    }
    /* (the first character before the length: most names differ there) */
    for (const gnu_attribute_rule &r : gnu_attribute_rules)
        if (length && r.name[0] == name[0] && strlen(r.name) == length &&
            !memcmp(r.name, name, length))
            return &r;
    return nullptr;
}

VPRIV AttributeRule gnu_attribute_rule_named(const char *name, size_t length)
{
    AttributeRule r;
    if (const gnu_attribute_rule *rule = gnu_attribute_rule_of(name, length)) {
        r.known = true;
        r.subjects = rule->subjects;
        r.flag = rule->flag;
    }
    return r;
}

/* whether the token ahead is the attribute-namespace gnu or __gnu__ */
bool parser::is_gnu_namespace(unsigned ahead)
{
    owned_buffer spelling;
    size_t n = tokens.spelling(position + ahead, spelling.get());
    return (n == 3 && !memcmp(spelling.data(), "gnu", 3)) ||
           (n == 7 && !memcmp(spelling.data(), "__gnu__", 7));
}

/* [dcl.attr.grammar]/6: whether the attribute-scoped-token of the tokens
   ahead has the meaning of __attribute__ of its name: a gnu:: one, and
   clang's always_inline, noinline, exclude_from_explicit_instantiation and
   require_constant_initialization by clang:: too (the third is how a newer
   libc++ spells it, the last LLVM's LLVM_REQUIRE_CONSTANT_INITIALIZATION) */
bool parser::has_gnu_meaning(unsigned scope, unsigned name)
{
    if (is_gnu_namespace(scope))
        return true;
    owned_buffer space, spelling;
    size_t n = tokens.spelling(position + scope, space.get());
    if (n != 5 || memcmp(space.data(), "clang", 5))
        return false;
    n = tokens.spelling(position + name, spelling.get());
    static const char *const clang[] = {"always_inline", "noinline",
                                        "exclude_from_explicit_instantiation",
                                        "require_constant_initialization"};
    for (const char *c : clang)
        if (strlen(c) == n && !memcmp(spelling.data(), c, n))
            return true;
    return false;
}

/* whether analysis has a rule for the attribute named by the token ahead */
bool parser::gnu_attribute_known(unsigned ahead)
{
    owned_buffer spelling;
    size_t n = tokens.spelling(position + ahead, spelling.get());
    return gnu_attribute_rule_of(spelling.data(), n);
}

/* ... and it is not one the standard syntax's rules take already */
bool parser::gnu_attribute_has_effect(unsigned ahead)
{
    owned_buffer spelling;
    size_t n = tokens.spelling(position + ahead, spelling.get());
    const gnu_attribute_rule *rule = gnu_attribute_rule_of(spelling.data(), n);
    return rule && strcmp(rule->name, "noreturn") &&
           !gnu_attribute_without_effect(rule->name);
}

/* [ext:clang_ext_vector_type] ext_vector_type or __ext_vector_type__ */
static bool spelling_is_ext_vector_type(const owned_buffer &spelling)
{
    const char *name = spelling.data();
    size_t length = spelling.size();
    if (length > 4 && name[0] == '_' && name[1] == '_') {
        name += 2;
        length -= 4;
    }
    return length == 15 && !memcmp(name, "ext_vector_type", 15);
}

/* [dcl.spec]/1: an attribute-specifier among the decl-specifiers appertains
   to the type the specifiers before it determine; clang's
   [[clang::ext_vector_type(N)]] (libc++'s libc, a partial specialization on
   T [[clang::ext_vector_type(N)]]) is the standard spelling of
   __attribute__((ext_vector_type(N))).  is: c is exactly that attribute,
   whose count is then in g. */
analysis_result semantic_analysis::clang_ext_vector_attribute(SyntaxElement c,
                                                              gnu_attributes &g,
                                                              bool &is)
{
    is = false;
    if (!c.is(syntax_kind::attribute_specifier) || c.size() != 5 ||
        !c[2].is(syntax_kind::attribute) || c[2].size() != 2 ||
        !c[2][0].is(syntax_kind::attribute_scoped_token) ||
        c[2][0].size() != 3 || !c[2][0][0].is_token() ||
        !c[2][0][2].is_token() ||
        !c[2][1].is(syntax_kind::attribute_argument_clause) ||
        c[2][1].size() != 3)
        return analysis_result::well_formed;
    owned_buffer ns, name;
    tokens.spelling(c[2][0][0].token(), ns.get());
    tokens.spelling(c[2][0][2].token(), name.get());
    if (ns.size() != 5 || memcmp(ns.data(), "clang", 5) ||
        !spelling_is_ext_vector_type(name) ||
        !tokens.files.behavior.has(extension::clang_ext_vector_type))
        return analysis_result::well_formed;
    is = true;
    return clang_ext_vector_count(c.index(), c[2][1][1], g);
}

/* [ext:clang_availability] the attribute at the token is clang's
   availability (or __availability__) */
bool parser::at_availability()
{
    if (!tokens.files.behavior.has(extension::clang_availability))
        return false;
    /* (by identifier number: availability or __availability__, the rule
       lookup's two spellings of it) */
    if (peek().kind != token_kind::identifier)
        return false;
    uint32_t id = tokens.identifier(position);
    return id == tokens.pp.identifier("availability", 12) + 1 ||
           id == tokens.pp.identifier("__availability__", 16) + 1;
}

/*
 * [ext:clang_availability] the arguments after availability's '(': a
 * version is a pp-number that need not be a literal
 * ([lex.ppnumber]/2: 10.12.1 converts to no token, so it is not an
 * expression).
 *
 *     attribute-specifier:
 *         __attribute__ ( ( clang-availability-attribute ) )
 *
 *     clang-availability-attribute:
 *         identifier ( identifier , clang-availability-clause-list )
 *
 * (and in any gnu-attribute-list)
 *
 *     clang-availability-clause-list:
 *         clang-availability-clause
 *         clang-availability-clause-list , clang-availability-clause
 *
 *     clang-availability-clause:
 *         identifier
 *         identifier = pp-number
 *         identifier = string-literal
 */
node_index parser::clang_availability_arguments()
{
    if (!at_identifier())
        return expected("a platform name", "ext.clang");
    add_token();
    while (accept(preprocessing_op_or_punc::COMMA)) {
        if (!at_attribute_identifier())
            return expected("an availability clause", "ext.clang");
        add_token();
        if (!accept(preprocessing_op_or_punc::EQUAL))
            continue;
        if (peek().preprocessing.kind != preprocessing_token_kind::pp_number &&
            peek().literal != literal_kind::string_literal)
            return expected("a version or a string-literal", "ext.clang");
        add_token();
    }
    return 0;
}

/* abi_tag's argument: one ordinary string-literal of identifier
   characters, the same as an earlier one */
analysis_result semantic_analysis::add_gnu_abi_tag(SyntaxRef at,
                                                   token_index literal,
                                                   gnu_attributes &g)
{
    if (tokens[literal].literal != literal_kind::string_literal)
        return not_supported_because(
            at, "ext.gnu",
            "an abi_tag argument that is not an ordinary string literal");
    owned_buffer tag;
    tokens.spelling(literal, tag.get());
    if (tag.size() < 3 || tag.data()[0] != '"')
        return not_supported_because(
            at, "ext.gnu",
            "an abi_tag argument that is empty or has a literal prefix");
    for (size_t i = 1; i + 1 < tag.size(); i++) {
        unsigned char ch = static_cast<unsigned char>(tag.data()[i]);
        if (!(ch == '_' || (ch >= '0' && ch <= '9') ||
              ((ch | 32) >= 'a' && (ch | 32) <= 'z')))
            return not_supported_because(at, "ext.gnu",
                                         "an abi_tag argument with a character "
                                         "not allowed in an identifier");
    }
    if (g.abi_tag) {
        /* two tags: their order in the name is sorted */
        owned_buffer before;
        tokens.spelling(g.abi_tag, before.get());
        if (before.size() != tag.size() ||
            memcmp(before.data(), tag.data(), tag.size()))
            return not_supported_because(
                at, "ext.gnu", "a second abi_tag that differs from the first");
    }
    g.abi_tag = literal;
    g.flags |= GnuFlag::abi_tag;
    return analysis_result::well_formed;
}

/*
 * The attributes of a gnu-attribute-specifier, wherever it is: before a
 * declaration, among its decl-specifiers or after a declarator (GCC
 * applies each to the declaration).  aligned: "The aligned attribute
 * specifies a minimum alignment for the variable or structure field,
 * measured in bytes. When specified, alignment must be an integer constant
 * power of 2.  Specifying no alignment argument implies the ideal
 * alignment for the target." (the target's largest, 16 on aarch64 and
 * x86-64, as clang's).  An attribute analysis has no rule for is
 * unsupported with ext.gnu.
 */
analysis_result semantic_analysis::gnu_attribute_specifier(SyntaxRef n,
                                                           gnu_attributes &g)
{
    /* (standard attributes without effect, or [[noreturn]]:
       leading_gnu_attributes) */
    GnuFlags standard;
    if (n.is(syntax_kind::attribute_specifier) &&
        attributes_as_gnu(n, standard)) {
        g.flags |= standard;
        return analysis_result::well_formed;
    }
    owned_array<SyntaxElement> attributes;
    owned_array<SyntaxRef> work;
    work.append(n);
    while (!work.empty()) {
        SyntaxRef next = work.back();
        work.resize(work.size() - 1);
        /* [[gnu::NAME]] (gnu_scoped_attribute_specifier) */
        bool scoped = next.is(syntax_kind::gnu_attribute_specifier) &&
                      next.size() &&
                      next[0].is(preprocessing_op_or_punc::LEFT_BRACKET);
        for (uint32_t i = 0; i < next.size(); i++) {
            SyntaxElement c = next[i];
            if (next == n && i == 0 && c.is_token())
                continue; /* __attribute__ or [ */
            if (scoped) {
                if (c.is(syntax_kind::attribute_using_prefix))
                    continue;
                if (c.is_token() &&
                    (tokens[c.token()].kind ==
                         token_kind::operator_or_punctuator ||
                     is_operator(tokens[c.token() + 1],
                                 preprocessing_op_or_punc::COLON_COLON)))
                    continue; /* punctuation, an attribute-namespace */
                if (c.is(syntax_kind::gnu_attribute)) {
                    attributes.append(c);
                    continue;
                }
                bool gnu_token =
                    c.is_token() &&
                    ((i &&
                      next[i - 1].is(preprocessing_op_or_punc::COLON_COLON)) ||
                     (next.size() > 2 &&
                      next[2].is(syntax_kind::attribute_using_prefix)));
                if (gnu_token) {
                    attributes.append(c);
                    continue;
                }
                if (attributes_as_gnu(c, standard)) {
                    g.flags |= standard;
                    continue;
                }
                return not_supported_because(
                    n, "ext.gnu",
                    "an attribute with an effect beside a gnu:: attribute");
            }
            if (c.is(syntax_kind::gnu_attribute))
                attributes.append(c);
            else if (c.is(syntax_kind::gnu_attribute_list,
                          syntax_kind::gnu_attribute_specifier))
                work.append(c);
            else if (c.is(syntax_kind::attribute_specifier) &&
                     attributes_as_gnu(c, standard))
                g.flags |= standard;
            else if (!c.is_token())
                return not_supported_because(
                    n, "ext.gnu",
                    "an unrecognized element in a GNU attribute specifier");
            else if (tokens[c.token()].kind !=
                     token_kind::operator_or_punctuator)
                /* an attribute without arguments: its token (or
                   __attribute__) */
                attributes.append(c);
        }
    }
    /* [ext:microsoft_declspec] (the keyword, extension_keyword::declspec) */
    bool declspec = syntax_parser.extension_keyword_of(
                        tokens[n.first_token()]) == extension_keyword::declspec;
    for (SyntaxElement a : attributes) {
        token_index name_token = a.token();
        uint32_t count = a.size();
        if (!a.is_token()) {
            if (!count || !a[0].is_token())
                return not_supported_because(
                    a.index(), "ext.gnu",
                    "a GNU attribute that does not start with a name");
            name_token = a[0].token();
        }
        owned_buffer spelling;
        tokens.spelling(name_token, spelling.get());
        const gnu_attribute_rule *rule =
            gnu_attribute_rule_of(spelling.data(), spelling.size());
        SyntaxRef at = n;
        if (!a.is_token())
            at = a.index();
        if (a.is_token() && ((spelling.size() == 13 &&
                              !memcmp(spelling.data(), "__attribute__", 13)) ||
                             (spelling.size() == 11 &&
                              !memcmp(spelling.data(), "__attribute", 11))))
            continue;
        if (!rule && g.ext_vector.allowed && count == 4 &&
            spelling_is_ext_vector_type(spelling)) {
            VTRY(r, clang_ext_vector_count(at, a[2], g));
            continue;
        }
        if (!rule && declspec)
            for (const gnu_attribute_rule &r : microsoft_declspec_rules)
                if (strlen(r.name) == spelling.size() &&
                    !memcmp(r.name, spelling.data(), spelling.size()))
                    rule = &r;
        /* clang's align_value(N), a hint about the alignment a pointer's
           value has: ignored in a system header, whose N is a constant it
           allows (<movdirintrin.h>) */
        static constexpr gnu_attribute_rule system_hint = {"align_value", {}};
        if (!rule && spelling.size() == 11 &&
            !memcmp(spelling.data(), "align_value", 11) &&
            in_system_header(name_token))
            rule = &system_hint;
        if (!rule)
            return not_supported_because(
                at, "ext.gnu", "an unrecognized GNU or __declspec attribute");
        /* clang's enable_if: the function a candidate only where the
           condition holds; on a constructor template's declarator
           (enable_if_allowed: libc++'s _CmpUnspecifiedParam, which allows
           the literal 0 alone) unchecked, so a call it would refuse is
           accepted; elsewhere a constant true condition (libc++'s
           _LIBCPP_PREFERRED_OVERLOAD) makes the function one of its own,
           preferred over one without (translation-unit.cpp,
           overload-resolution.cpp); any other condition is not analysed */
        if (rule->flag == GnuFlag::enable_if) {
            if (enable_if_allowed)
                continue;
            SyntaxElement condition;
            if (count == 6) {
                condition = a[2];
            } else if (count == 4 && a[2].is(syntax_kind::initializer_list) &&
                       a[2].size() == 3) {
                condition = a[2][0];
            } else {
                return not_supported_because(
                    at, "ext.gnu",
                    "an enable_if attribute without two arguments where "
                    "not allowed");
            }
            /* [impl.clang] a function template's condition on its
               parameters is not evaluated: a call that would choose the
               template is refused (overload resolution) */
            if (enable_if_template_allowed &&
                !constant_true_condition(at, condition)) {
                enable_ifs_unanalysed++;
                g.flags |= GnuFlag::enable_if;
                continue;
            }
            if (enable_if_deferral_allowed &&
                !constant_true_condition(at, condition)) {
                diagnose_if_condition d;
                d.at = at.first_token();
                d.source = condition;
                pending_enable_ifs.append(d);
                enable_ifs_deferred++;
                g.flags |= GnuFlag::enable_if;
                continue;
            }
            bool constant = false, value = false;
            VTRY(r, bool_constant_expression(at, condition, constant, value));
            if (!constant || !value)
                return not_supported_because(
                    at, "ext.gnu",
                    "an enable_if condition that is not constant true");
            VTRY_SET(r, enable_if_condition_added(condition, g.enable_if));
            g.flags |= GnuFlag::enable_if;
            continue;
        }
        if (!strcmp(rule->name, "assume_aligned")) {
            /* clang checks the alignment (a power of two), also per
               specialization: only the one-argument form with a constant
               is accepted */
            uint64_t assumed = 0;
            if (count == 4) {
                VTRY(r, gnu_integer_argument(at, a[2], assumed));
            }
            if (!assumed || (assumed & (assumed - 1)))
                return not_supported_because(
                    at, "ext.gnu",
                    "an assume_aligned attribute that is not one constant "
                    "power of two");
            continue;
        }
        if (rule->flag == GnuFlag::aligned) {
            uint64_t alignment = 16;
            if (count == 4) {
                VTRY(r, gnu_integer_argument(at, a[2], alignment));
                if (!alignment || (alignment & (alignment - 1)) ||
                    alignment > (1u << 28))
                    /* clang: "requested alignment is not a power of 2" */
                    return not_supported_because(
                        at, "ext.gnu",
                        "an aligned attribute whose alignment is not a power "
                        "of two up to 2^28");
            } else if (count > 1 && count != 3) {
                return not_supported_because(
                    at, "ext.gnu",
                    "an aligned attribute with an unrecognized argument form");
            }
            if (alignment > g.aligned)
                g.aligned = alignment;
            continue;
        }
        if (rule->flag == GnuFlag::constructor ||
            rule->flag == GnuFlag::destructor) {
            /* the priority: an integer constant, 0 to 65535 (clang:
               "'constructor' attribute requires integer constant between 0
               and 65535 inclusive") */
            uint64_t priority = 0;
            if (count == 4) {
                VTRY(r, gnu_integer_argument(at, a[2], priority));
                if (priority > 65535)
                    return not_supported_because(
                        at, "ext.gnu",
                        "a constructor or destructor attribute priority above "
                        "65535");
            } else if (count > 1 && count != 3) {
                return not_supported_because(
                    at, "ext.gnu",
                    "a constructor or destructor attribute with an "
                    "unrecognized argument form");
            }
            g.flags |= rule->flag;
            g.priority = static_cast<uint32_t>(priority);
            continue;
        }
        if (!strcmp(rule->name, "init_priority")) {
            /* [impl.clang] clang knows no [[gnu::init_priority]]: ignored
               with a warning */
            if (name_token &&
                is_operator(tokens[name_token - 1],
                            preprocessing_op_or_punc::COLON_COLON))
                continue;
            /* an integer constant, 0 to 65535 (clang: "'init_priority'
               attribute requires integer constant between 0 and 65535
               inclusive"); 0 to 100 are "reserved for internal use" (an
               error, except in a system header: libc++'s own objects) */
            uint64_t priority = 0;
            if (count != 4)
                return not_supported_because(
                    at, "ext.gnu",
                    "an init_priority attribute with an unrecognized "
                    "argument form");
            VTRY(r, gnu_integer_argument(at, a[2], priority));
            if (priority > 65535)
                return ill_formed(at,
                                  "an init_priority shall be between 0 and "
                                  "65535 inclusive",
                                  "ext.gnu");
            if (priority < 101 && !in_system_header(name_token))
                /* (clang's error, a warning under
                   -Wno-error=init-priority-reserved) */
                return not_supported_because(
                    at, "ext.gnu",
                    "an init_priority below 101 outside a system header");
            if (!priority)
                return not_supported_because(at, "ext.gnu",
                                             "an init_priority of 0");
            g.priority = static_cast<uint32_t>(priority);
            continue;
        }
        if (rule->flag == GnuFlag::cleanup) {
            VTRY(r, gnu_cleanup_function(at, a, count, g));
            continue;
        }
        if (rule->flag == GnuFlag::mode) {
            /* one identifier: the mode */
            if (count != 4 || !a[2].is_token() ||
                tokens[a[2].token()].kind != token_kind::identifier || g.mode)
                return not_supported_because(
                    at, "ext.gnu",
                    "a mode attribute without one mode name, or a second mode "
                    "attribute");
            g.mode = a[2].token();
            g.flags |= GnuFlag::mode;
            continue;
        }
        if (rule->flag == GnuFlag::vector_size) {
            uint64_t bytes = 0;
            if (count != 4 || g.vector_bytes)
                return not_supported_because(
                    at, "ext.gnu",
                    "a vector_size attribute without one argument, or a second "
                    "vector_size");
            VTRY(r, gnu_integer_argument(at, a[2], bytes));
            if (!bytes)
                return ill_formed(at, "zero vector size", "ext.gnu");
            g.vector_bytes = bytes;
            g.flags |= GnuFlag::vector_size;
            continue;
        }
        if (rule->flag == GnuFlag::section) {
            /* one ordinary string-literal: "section-name" */
            if (count != 4 || !a[2].is_token() ||
                tokens[a[2].token()].literal != literal_kind::string_literal)
                return not_supported_because(
                    at, "ext.gnu",
                    "a section attribute whose argument is not an ordinary "
                    "string literal");
            owned_buffer name;
            tokens.spelling(a[2].token(), name.get());
            if (name.size() < 2 || name.data()[0] != '"' ||
                memchr(name.data(), '\\', name.size()))
                return not_supported_because(at, "ext.gnu",
                                             "a section attribute name with a "
                                             "literal prefix or an escape");
            g.section = a[2].token();
            g.flags |= GnuFlag::section;
            continue;
        }
        if (rule->flag == GnuFlag::default_visibility) {
            owned_buffer value;
            if (count == 4 && a[2].is_token())
                tokens.spelling(a[2].token(), value.get());
            if (value.size() == 9 && !memcmp(value.data(), "\"default\"", 9)) {
                /* (the last visibility attribute decides) */
                if (strcmp(rule->name, "type_visibility")) {
                    g.flags -= GnuFlag::hidden_visibility;
                    g.flags |= GnuFlag::default_visibility;
                } else {
                    g.flags |= gnu_type_visibility_default;
                }
                continue;
            }
            /* visibility("hidden") on a function or variable (the
               declaration's kind decides where it is allowed);
               type_visibility's is a class's */
            bool type_visibility = !strcmp(rule->name, "type_visibility");
            if (type_visibility || value.size() != 8 ||
                memcmp(value.data(), "\"hidden\"", 8))
                return not_supported_because(
                    at, "ext.gnu",
                    "a visibility attribute other than default or hidden");
            g.flags -= GnuFlag::default_visibility;
            g.flags |= GnuFlag::hidden_visibility;
            continue;
        }
        if (rule->flag == GnuFlag::abi_tag) {
            if (count != 4 || !a[2].is_token())
                return not_supported_because(
                    at, "ext.gnu",
                    "an abi_tag attribute without exactly one argument");
            VTRY(r, add_gnu_abi_tag(at, a[2].token(), g));
            continue;
        }
        if (rule->flag == GnuFlag::diagnose_if) {
            VTRY(r, diagnose_if_attribute(at, a, count));
            g.flags |= GnuFlag::diagnose_if;
            continue;
        }
        if (rule->flag == GnuFlag::unavailable) {
            /* at most one ordinary string-literal, the message */
            if (count > 1 && count != 3 &&
                (count != 4 || !a[2].is_token() ||
                 tokens[a[2].token()].literal != literal_kind::string_literal))
                return not_supported_because(
                    at, "ext.gnu",
                    "an unavailable attribute whose argument is not one string "
                    "literal");
            g.flags |= GnuFlag::unavailable;
            continue;
        }
        /* the others take no arguments analysis has rules for (format's
           and nonnull's say nothing to code generation) */
        if (count > 1 && rule->flag && rule->flag != GnuFlag::nonnull)
            return not_supported_because(at, "ext.gnu",
                                         "an argument on a GNU attribute that "
                                         "has no rules for arguments");
        g.flags |= rule->flag;
    }
    return analysis_result::well_formed;
}

/* an attribute's argument that is an integer constant expression */
analysis_result semantic_analysis::gnu_integer_argument(SyntaxRef at,
                                                        SyntaxElement argument,
                                                        uint64_t &value)
{
    expression_meaning e;
    VTRY(r, expression(argument, e));
    /* converted to a prvalue ([expr.const]/8): a constexpr variable's
       value */
    VTRY_SET(r, operand_value(at, e));
    if (!is_integral(e.type) || e.category != value_category::prvalue)
        return not_supported_because(
            at, "ext.gnu",
            "a GNU attribute integer argument that is not an integral prvalue");
    bool constant = false;
    VTRY_SET(r, constant_expression(at, e, constant));
    if (!constant)
        return not_supported_because(
            at, "ext.gnu",
            "a GNU attribute integer argument that is not a constant");
    value = e.value;
    return analysis_result::well_formed;
}

/*
 * cleanup (GCC manual 6.34.1, Common Variable Attributes): "The cleanup
 * attribute runs a function when the variable goes out of scope.  This
 * attribute can only be applied to auto function scope variables; it may
 * not be applied to parameters or variables with static storage duration.
 * The function must take one parameter, a pointer to a type compatible
 * with the variable.  The return value of the function (if any) is
 * ignored."  The argument is the unqualified name of one function that is
 * not overloaded (clang: "'cleanup' argument not a function" otherwise);
 * where the variable is automatic and what the function takes is checked
 * where the declaration is.
 */
analysis_result semantic_analysis::gnu_cleanup_function(SyntaxRef at,
                                                        SyntaxElement a,
                                                        uint32_t count,
                                                        gnu_attributes &g)
{
    if (count != 4 || !a[2].is_token() ||
        tokens[a[2].token()].kind != token_kind::identifier || g.cleanup)
        return not_supported_because(at, "ext.gnu",
                                     "a cleanup attribute without one function "
                                     "name, or a second cleanup");
    lookup_result found =
        lookup_unqualified(tokens.identifier(a[2].token()), lookup_filter::any);
    if (!found.entity || found.unknown || found.ambiguous ||
        entity_table[found.entity].kind != entity_kind::function ||
        (entity_table[found.entity].enclosing &&
         entity_table[entity_table[found.entity].enclosing].kind ==
             entity_kind::class_type))
        /* (a member function needs an object: not GCC's cleanup) */
        return not_supported_because(
            at, "ext.gnu",
            "a cleanup attribute naming something that is not a usable "
            "non-member function");
    owned_array<entity_index> set;
    overload_set(found.entity, set);
    if (set.size() != 1)
        return not_supported_because(
            at, "ext.gnu", "a cleanup attribute naming an overloaded function");
    g.cleanup = found.entity;
    g.flags |= GnuFlag::cleanup;
    return analysis_result::well_formed;
}

/* a cleanup function takes one parameter, a pointer ("a pointer to a type
   compatible with the variable": the conversion is C's) */
bool semantic_analysis::gnu_cleanup_takes_pointer(entity_index function) const
{
    type_index f = entity_table[function].type.unqualified();
    return type_table[f].kind == type_kind::function &&
           type_table[f].parameter_count == 1 &&
           type_table[type_table.parameters(f)[0].unqualified()].kind ==
               type_kind::pointer;
}

/*
 * mode (GCC manual 6.39.1, Common Variable Attributes): "This attribute
 * specifies the data type for the declaration—whichever type corresponds
 * to the mode mode.  This in effect lets you request an integer or
 * floating-point type according to its width."  The integer modes QI, HI,
 * SI, DI and TI (8 to 128 bits) of an integer type, which keep its
 * signedness (<sys/types.h>'s int8_t), and byte, word and pointer; the floating-point and
 * complex modes of a floating-point or complex type: SF and DF (float and
 * double), XF (long double, x87), TF (binary128: long double where that
 * is binary128, else __float128), and the complex modes SC, DC, XC and TC
 * of them; with or without the underscores around the name.
 */
analysis_result semantic_analysis::gnu_mode_type(SyntaxRef at, token_index mode,
                                                 qualified_type &type)
{
    owned_buffer spelling;
    tokens.spelling(mode, spelling.get());
    const char *name = spelling.data();
    size_t length = spelling.size();
    if (length > 4 && name[0] == '_' && name[1] == '_' &&
        name[length - 1] == '_' && name[length - 2] == '_') {
        name += 2;
        length -= 4;
    }
    /* byte, word and pointer name an integer mode by the target's widths
       (word and pointer: those of a pointer; unwind_word too) */
    const char *spelled = name;
    if (length == 4 && !memcmp(name, "byte", 4))
        spelled = "QI";
    else if ((length == 4 && !memcmp(name, "word", 4)) ||
             (length == 7 && !memcmp(name, "pointer", 7)) ||
             (length == 11 && !memcmp(name, "unwind_word", 11))) {
        spelled = "SI";
        if (pointer_size() == 8)
            spelled = "DI";
    } else if (length != 2) {
        return not_supported_because(
            at, "ext.gnu", "a mode attribute with an unrecognized mode name");
    }
    name = spelled;
    fundamental_type integer = fundamental_of(type);
    if (type_table[type.unqualified()].kind == type_kind::fundamental &&
        fundamental_type_is_integral(integer) &&
        integer != fundamental_type::bool_ && name[1] == 'I') {
        const implementation_defined_behavior &b = tokens.files.behavior;
        bool negative = fundamental_type_is_signed(b, integer);
        fundamental_type t = fundamental_type::none;
        switch (name[0]) {
        case 'Q':
            t = fundamental_type::unsigned_char;
            if (negative)
                t = fundamental_type::signed_char;
            break;
        case 'H':
            t = fundamental_type::unsigned_short_int;
            if (negative)
                t = fundamental_type::short_int;
            break;
        case 'S':
            t = fundamental_type::unsigned_int;
            if (negative)
                t = fundamental_type::int_;
            break;
        case 'D':
            /* 64 bits: long where it has them, as clang's int64_t */
            if (b.long_width == 64) {
                t = fundamental_type::unsigned_long_int;
                if (negative)
                    t = fundamental_type::long_int;
            } else {
                t = fundamental_type::unsigned_long_long_int;
                if (negative)
                    t = fundamental_type::long_long_int;
            }
            break;
        case 'T':
            t = fundamental_type::unsigned_int128;
            if (negative)
                t = fundamental_type::int128;
            break;
        default:
            return not_supported_because(
                at, "ext.gnu",
                "a mode attribute with an unrecognized integer mode");
        }
        type = qualified_type::make(type_table.fundamental(t), type.cv());
        return analysis_result::well_formed;
    }
    const type_kind kind = type_table[type.unqualified()].kind;
    qualified_type base = type;
    if (kind == type_kind::complex)
        base = type_table[type.unqualified()].operand;
    if (!fundamental_type_is_floating(fundamental_of(base)) &&
        fundamental_of(base) != fundamental_type::float128)
        return not_supported_because(at, "ext.gnu",
                                     "a floating mode attribute on a type that "
                                     "is not floating or complex");
    /* the second letter C says complex, F real */
    bool complex = name[1] == 'C';
    if (!complex && name[1] != 'F')
        return not_supported_because(
            at, "ext.gnu",
            "a mode attribute whose mode is neither float nor complex float");
    if (complex != (kind == type_kind::complex))
        return not_supported_because(
            at, "ext.gnu",
            "a mode attribute that changes between real and complex");
    fundamental_type t = fundamental_type::none;
    switch (name[0]) {
    case 'S':
        t = fundamental_type::float_;
        break;
    case 'D':
        t = fundamental_type::double_;
        break;
    case 'X':
        if (tokens.files.behavior.long_double_fraction_bits != 63)
            return not_supported_because(
                at, "ext.gnu",
                "an XF or XC mode where long double is not the x87 format");
        t = fundamental_type::long_double;
        break;
    case 'T':
        t = fundamental_type::float128;
        if (tokens.files.behavior.long_double_fraction_bits == 112)
            t = fundamental_type::long_double;
        break;
    default:
        return not_supported_because(
            at, "ext.gnu",
            "a mode attribute with an unrecognized floating mode size");
    }
    type_index made = type_table.fundamental(t);
    if (complex)
        made = type_table.complex_of(qualified_type::make(made, cv_none));
    type = qualified_type::make(made, type.cv());
    return analysis_result::well_formed;
}

/*
 * [impl.clang] clang mangles an enable_if condition as the expression
 * written (__enable_if__(1, "") is Li1E): its terms in prefix order,
 * [abi:expressions]' order.  Parentheses are not mangled; sizeof and
 * alignof of what is no template parameter's are their values, of type
 * bool where converted to bool (boolean).
 */
analysis_result semantic_analysis::enable_if_condition_terms(SyntaxElement e,
                                                             bool boolean)
{
    enable_if_term term;
    SyntaxElement operands[3];
    uint32_t count = 0;
    bool valued = false, size_or_alignment = false;
    /* the operands converted to bool, a bit each */
    uint32_t boolean_operands = 0;
    if (!e.is_token() && e.is(syntax_kind::postfix_expression) &&
        e.size() >= 3 && e[1].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return enable_if_call_terms(e);
    if (e.is(syntax_kind::primary_expression) && e.size() == 3 &&
        e[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return enable_if_condition_terms(e[1], boolean);
    if (e.is(syntax_kind::unary_expression) &&
        (e[0].is(standard_keyword::sizeof_) ||
         e[0].is(standard_keyword::alignof_))) {
        valued = true;
        size_or_alignment = true;
    } else if (e.is(syntax_kind::unary_expression) && e.size() == 2) {
        if (e[0].is(preprocessing_op_or_punc::EXCLAMATION))
            boolean_operands = 1;
        term.kind = enable_if_term_kind::prefix_operator;
        term.op = e[0];
        operands[count++] = e[1];
    } else if (e.is(syntax_kind::conditional_expression) && e.size() == 5) {
        term.kind = enable_if_term_kind::conditional;
        boolean_operands = 1;
        operands[count++] = e[0];
        operands[count++] = e[2];
        operands[count++] = e[4];
    } else if (!e.is_token() && e.size() == 3 &&
               (e.is(syntax_kind::additive_expression,
                     syntax_kind::multiplicative_expression,
                     syntax_kind::shift_expression,
                     syntax_kind::relational_expression,
                     syntax_kind::equality_expression) ||
                e.is(syntax_kind::and_expression,
                     syntax_kind::exclusive_or_expression,
                     syntax_kind::inclusive_or_expression,
                     syntax_kind::logical_and_expression,
                     syntax_kind::logical_or_expression))) {
        term.kind = enable_if_term_kind::binary_operator;
        term.op = e[1];
        if (e.is(syntax_kind::logical_and_expression,
                 syntax_kind::logical_or_expression))
            boolean_operands = 3;
        operands[count++] = e[0];
        operands[count++] = e[2];
    } else if (e.is_token() || e.is(syntax_kind::qualified_id)) {
        /* a literal or a name */
        valued = true;
    }
    if (valued) {
        expression_meaning m;
        unevaluated++;
        analysis_result r = expression(e, m);
        unevaluated--;
        if (r != analysis_result::well_formed)
            return r;
        const struct type record = type_table[m.type.unqualified()];
        bool integral = record.kind == type_kind::fundamental &&
                        fundamental_type_is_integral(record.fundamental);
        bool enumeration = record.kind == type_kind::enumeration;
        uint32_t position = 0;
        for (uint32_t i = 0; i < condition_parameter_count && m.entity; i++)
            if (diagnose_if_parameters[condition_first_parameter + i] ==
                m.entity)
                position = i + 1;
        if (position) {
            term.kind = enable_if_term_kind::parameter;
            term.value = position;
        } else if (m.entity &&
                   (entity_table[m.entity].kind == entity_kind::variable ||
                    entity_table[m.entity].kind == entity_kind::function)) {
            term.kind = enable_if_term_kind::external;
            term.entity = m.entity;
        } else if (m.category == value_category::prvalue &&
                   m.evaluation == constness::constant &&
                   (integral || enumeration)) {
            term.kind = enable_if_term_kind::literal;
            term.type = qualified_type::make(m.type.unqualified(), cv_none);
            fundamental_type held = record.fundamental;
            if (enumeration)
                held = as_enumeration(m.type)->underlying();
            __int128 value =
                integer_value(tokens.files.behavior, held, m.value);
            if (size_or_alignment && boolean) {
                term.type = qualified_type::make(
                    type_table.fundamental(fundamental_type::bool_), cv_none);
                value = value != 0;
            }
            term.negative = value < 0;
            if (term.negative)
                value = -value;
            term.value = static_cast<uint64_t>(value);
        }
    }
    enable_if_terms.append(term);
    for (uint32_t i = 0; i < count; i++) {
        VTRY(r,
             enable_if_condition_terms(operands[i], boolean_operands >> i & 1));
    }
    return analysis_result::well_formed;
}

/* [abi:expressions] cl <expression>+ E: a call of a function named, the
   function the analysis chose, then the arguments as written */
analysis_result semantic_analysis::enable_if_call_terms(SyntaxElement e)
{
    expression_meaning m;
    unevaluated++;
    analysis_result r = expression(e, m);
    unevaluated--;
    if (r != analysis_result::well_formed)
        return r;
    enable_if_term term, callee;
    if (m.node && semantics[m.node].kind == semantic_kind::call) {
        uint32_t named = semantics[m.node].a;
        if (named && semantics[named].kind == semantic_kind::entity &&
            entity_table[semantics[named].entity_a()].kind ==
                entity_kind::function &&
            !entity_table[semantics[named].entity_a()].nonstatic_member) {
            term.kind = enable_if_term_kind::call;
            callee.kind = enable_if_term_kind::external;
            callee.entity = semantics[named].entity_a();
        }
    }
    enable_if_terms.append(term);
    if (term.kind != enable_if_term_kind::call)
        return analysis_result::well_formed;
    enable_if_terms.append(callee);
    if (!e[2].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS)) {
        SyntaxElement list = e[2];
        if (!list.is_token() && list.is(syntax_kind::initializer_list)) {
            for (uint32_t i = 0; i < list.size(); i += 2) {
                VTRY(one, enable_if_condition_terms(list[i], false));
            }
        } else {
            VTRY(one, enable_if_condition_terms(list, false));
        }
    }
    enable_if_term end;
    end.kind = enable_if_term_kind::argument_end;
    enable_if_terms.append(end);
    return analysis_result::well_formed;
}

analysis_result
semantic_analysis::enable_if_condition_added(SyntaxElement condition,
                                             uint32_t &chain)
{
    enable_if_condition added;
    added.previous = chain;
    added.first = static_cast<uint32_t>(enable_if_terms.size());
    VTRY(r, enable_if_condition_terms(condition, true));
    added.count = static_cast<uint32_t>(enable_if_terms.size()) - added.first;
    enable_if_chains.append(added);
    chain = static_cast<uint32_t>(enable_if_chains.size());
    return analysis_result::well_formed;
}

uint32_t semantic_analysis::enable_if_joined(uint32_t first, uint32_t second)
{
    if (!first)
        return second;
    if (!second || first == second)
        return first;
    enable_if_condition added = enable_if_chains[second - 1];
    added.previous = enable_if_joined(first, added.previous);
    enable_if_chains.append(added);
    return static_cast<uint32_t>(enable_if_chains.size());
}

/* ... of a declarator, and among (or before) a decl-specifier-seq */
analysis_result
semantic_analysis::gnu_attribute_specifier(SyntaxRef n, declarator_meaning &m)
{
    gnu_attributes g;
    g.aligned = m.aligned;
    g.flags = m.gnu_flags;
    g.section = m.section;
    g.abi_tag = m.abi_tag;
    g.mode = m.mode;
    g.vector_bytes = m.vector_bytes;
    g.ext_vector = m.ext_vector;
    g.ext_vector.allowed =
        m.ext_vector.allowed &&
        tokens.files.behavior.has(extension::clang_ext_vector_type);
    g.priority = m.gnu_priority;
    g.cleanup = m.gnu_cleanup;
    g.enable_if = m.enable_if;
    analysis_result r = gnu_attribute_specifier(n, g);
    m.gnu_priority = g.priority;
    m.gnu_cleanup = g.cleanup;
    m.enable_if = g.enable_if;
    m.mode = g.mode;
    m.vector_bytes = g.vector_bytes;
    m.ext_vector = g.ext_vector;
    m.aligned = g.aligned;
    m.gnu_flags = g.flags;
    m.section = g.section;
    m.abi_tag = g.abi_tag;
    return r;
}

analysis_result semantic_analysis::gnu_attribute_specifier(SyntaxRef n,
                                                           specified &s)
{
    gnu_attributes g;
    g.aligned = s.aligned;
    g.flags = s.gnu_flags;
    g.section = s.section;
    g.abi_tag = s.abi_tag;
    g.priority = s.gnu_priority;
    g.cleanup = s.gnu_cleanup;
    g.enable_if = s.enable_if;
    g.ext_vector = s.ext_vector;
    g.ext_vector.allowed =
        s.ext_vector.allowed &&
        tokens.files.behavior.has(extension::clang_ext_vector_type);
    if (s.vector_size_allowed)
        g.vector_bytes = s.vector_bytes;
    analysis_result r = gnu_attribute_specifier(n, g);
    s.ext_vector = g.ext_vector;
    s.gnu_priority = g.priority;
    s.gnu_cleanup = g.cleanup;
    s.enable_if = g.enable_if;
    if (g.mode || (g.vector_bytes && !s.vector_size_allowed))
        /* the mode of a decl-specifier's attribute, and vector_size outside
           the decl-specifier-seq: not analysed */
        return not_supported_because(
            n, "ext.gnu",
            "a mode or vector_size attribute among the decl-specifiers");
    s.vector_bytes = g.vector_bytes;
    s.aligned = g.aligned;
    s.gnu_flags = g.flags;
    s.section = g.section;
    s.abi_tag = g.abi_tag;
    return r;
}

analysis_result
semantic_analysis::refuse_unapplied_attributes(SyntaxRef at, GnuFlags flags,
                                               token_index section)
{
    const GnuFlags unapplied =
        GnuFlag::preserve_most | GnuFlag::preserve_all | GnuFlag::weak |
        GnuFlag::used | GnuFlag::section | GnuFlag::packed | GnuFlag::aligned |
        GnuFlag::mode | GnuFlag::vector_size | GnuFlag::constructor |
        GnuFlag::destructor | GnuFlag::cleanup;
    if (flags.any(unapplied) || section)
        return not_supported_because(
            at, "ext.gnu",
            "a symbol or layout attribute on a friend, a special member or "
            "a lambda");
    return analysis_result::well_formed;
}

analysis_result
semantic_analysis::refuse_unapplied_leading_attributes(SyntaxRef declaration)
{
    gnu_attributes g;
    for (uint32_t i = 0; i < leading_gnu_attributes(declaration); i++) {
        VTRY(r, gnu_attribute_specifier(declaration[i], g));
    }
    GnuFlags flags = g.flags;
    if (g.aligned)
        flags |= GnuFlag::aligned;
    return refuse_unapplied_attributes(declaration, flags, g.section);
}

} // namespace cplusplus
