/*
 * variables.cpp: [dcl.pre]/11, [dcl.init] the variable an object declaration
 * declares and its initializer.
 */
module;

#include <utility>
#include <algorithm>
#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_template;
import :rules_basic;
import :rules_declaration;
import :rules_class;
import :context;
import :rules_initialization;

extern "C++" {

namespace cplusplus::sema
{

static Checked constinit_redeclared(Context &context, SyntaxElement constinit_,
                                    SyntaxElement id, Variable earlier,
                                    bool defines);
static Type earlier_bound(Context &context, SyntaxElement id, Type type,
                          bool constexpr_);
static bool bound_at_instantiation(Context &context, SyntaxElement id);
static bool same_declared_type(Context &context, Type earlier, Type later);
static Analysed<Expression> initial_value(InitializationRules &initialization,
                                          Type type,
                                          Optional<Expression> analysed,
                                          SyntaxElement initializer);

/* the first run-time bound of the variably sized `type` */
static Expression bound_of(Context &context, Type type)
{
    ArrayType array = *type.as_array();
    while (!array.is_variable())
        array = *array.element().as_array();
    return context.expression(array.variable_bound());
}

/* [basic.def]/5, in clang's words: an array of unknown bound, or the
   incomplete type an array is of */
Failed VariableRules::incomplete_variable(SyntaxElement id, Type type)
{
    context.declarator_refused(id);
    Type incomplete = type;
    while (auto array = incomplete.as_array()) {
        if (!array->has_bound() && !array->is_variable())
            return context.ill_formed(id, "dcl.array",
                                      "definition of variable with array "
                                      "type needs an explicit size or an "
                                      "initializer");
        incomplete = array->element();
    }
    return incomplete_variable_type(context, context.location(id), incomplete);
}

/* [ext:gnu_attributes] [impl.clang] auto deduced from a name declared
   through an aligned typedef-name keeps the typedef-name */
Checked VariableRules::alias_not_kept(Location at, Type deduced,
                                      Expression initial)
{
    deduced = deduced.without_reference();
    if (!context.has_realigned(deduced))
        return done;
    auto alias = expression_alias(context, initial);
    if (alias && !*alias)
        return done;
    return context.not_yet(at, "ext:gnu_attributes",
                           "a type deduced from an expression that may be of "
                           "a typedef-name of another alignment");
}

Checked VariableRules::deduced_alias(Variable variable)
{
    auto initializer = variable.initializer();
    if (!initializer)
        return done;
    Expression source = *initializer;
    while (source.kind() == ExpressionKind::LvalueToRvalue)
        source = source.operand();
    Type type = variable.type().without_reference();
    auto pointer = type.as_pointer();
    if (pointer)
        type = pointer->pointee();
    if (!context.has_realigned(type))
        return done;
    /* (each instance asks again) */
    if (source.is_value_dependent())
        return done;
    Optional<AliasAlignment> alias;
    if (pointer && source.kind() == ExpressionKind::AddressOf) {
        alias = expression_alias(context, source.operand());
    } else if (pointer) {
        if (source.kind() == ExpressionKind::Name &&
            source.named().as_variable())
            alias = source.named().symbol_attributes().alias();
        /* (a cast's type, or a pointer declared as its type is) */
        const bool is_as_typed =
            alias || (source.kind() == ExpressionKind::Conversion &&
                      source.is_explicit());
        if (is_as_typed && !(alias && *alias) &&
            !context.pointer_carries_alignment(source.type()))
            return done;
        if (alias && !*alias)
            alias = none_value;
    } else if (!type.as_array()) {
        alias = expression_alias(context, source);
    }
    /* (what is reached through a pointer is accessed as the least aligned
       of its type: only a later deduction from it needs to know) */
    if (!alias && pointer) {
        context.carry_alignment(type, Context::Carried::Pointee);
        return done;
    }
    // TODO: #2213 a member declared without the typedef-name is refused too
    if (!alias)
        return context.not_yet(variable.where(), "ext:gnu_attributes",
                               "a type deduced from an expression that may "
                               "be of a typedef-name of another alignment");
    if (!alias->bytes)
        return done;
    SymbolAttributes of_type;
    of_type.alias_alignment = alias->bytes;
    if (!pointer && !variable.type().as_reference())
        if (auto natural = context.layout(type);
            natural && alias->bytes > natural->alignment)
            of_type.alignment = alias->bytes;
    if (pointer)
        context.carry_alignment(type, Context::Carried::Pointee);
    variable.add_symbol_attributes(context, of_type);
    return done;
}

Checked VariableRules::global_register(Variable variable, Name label)
{
    if (variable.storage_duration() == StorageDuration::Automatic)
        return done;
    if (!context.names_register(label))
        return context.ill_formed(variable.where(), "ext:gnu_asm_labels",
                                  "unknown register name '{}' in asm", label);
    size_t length = 0;
    const char *spelled = context.spelling(label, &length);
    OwnedBuffer name;
    common::buffer_append(name.get(), spelled, length);
    common::buffer_append(name.get(), "", 1);
    const uint32_t bits = frontend::assembly_global_register_bits(
        context.is_x86_64(), name.data());
    if (!bits)
        return context.ill_formed(variable.where(), "ext:gnu_asm_labels",
                                  "register '{}' unsuitable for global "
                                  "register variables on this target",
                                  label);
    Type type = variable.type();
    if (auto layout = context.layout(type); layout && layout->size * 8 != bits)
        return context.ill_formed(variable.where(), "ext:gnu_asm_labels",
                                  "size of register '{}' does not match "
                                  "variable size",
                                  label);
    if (!type.is_integral() && !type.is_unscoped_enumeration() &&
        !type.as_pointer())
        return context.ill_formed(variable.where(), "ext:gnu_asm_labels",
                                  "unsupported type for named register "
                                  "variable");
    return context.not_yet(variable.where(), "ext:gnu_asm_labels",
                           "a register variable at namespace scope");
}

/* [ext:gnu_attributes]: what the attributes ask of a variable's symbol
   (clang ignores nothrow on one, and gives constructor, target and
   gnu_inline to functions only) */
Checked VariableRules::variable_effects(Variable variable,
                                        const AttributeEffects &effects)
{
    const SymbolAttributes &asked = effects.symbol;
    if (effects.locks && effects.returns_lock &&
        !variable.scope().is_templated() &&
        variable.scope().kind() != ScopeKind::Class)
        if (Checked checked = lock_names(context, effects.locks); !checked)
            return checked;
    if (asked.before_main || asked.after_main || asked.target ||
        asked.gnu_inline || asked.nothrow || asked.no_specializations ||
        (asked.requests & function_requests))
        return no_effects(context, effects);
    if (asked.tls_model != ThreadModel::Unsaid && !variable.is_thread_local())
        return context.ill_formed(effects.at, "ext:gnu_attributes",
                                  "'tls_model' attribute only applies to "
                                  "thread-local variables");
    /* (an automatic variable has no symbol; register's asm label names a
       machine register) */
    bool automatic = variable.storage_duration() != StorageDuration::Static;
    if (effects.cleanup) {
        if (!automatic || !variable.scope().is_block())
            context.warning(context.location(effects.at), "ignored-attributes",
                            "'cleanup' attribute only applies to local "
                            "variables");
        else if (Checked checked = CleanupRules(context).cleanup_of(
                     variable, effects.cleanup);
                 !checked)
            return checked;
    }
    if (asked.asks(SymbolRequest::NoDestroy) &&
        variable.storage_duration() == StorageDuration::Automatic)
        return context.ill_formed(effects.at, "ext:gnu_attributes",
                                  "no_destroy attribute can only be applied to "
                                  "a variable with static or thread storage "
                                  "duration");
    if (asked.asks(SymbolRequest::ConstantInitialization)) {
        if (automatic)
            return context.ill_formed(
                effects.at, "ext:clang_require_constant_initialization",
                "'require_constant_initialization' attribute only applies "
                "to global variables");
        /* (checked here where the declaration has its initializer, else
           where it is defined, as constinit) */
        context.declared_constinit(variable);
        if (auto initializer = variable.initializer()) {
            InitializationRules initialization(
                context, {.kind = InitializedEntity::Kind::Variable,
                          .written = SyntaxElement()});
            if (Checked checked = initialization.check_constinit(
                    context.location(effects.at), variable, *initializer,
                    variable.where());
                !checked)
                return checked;
        }
    }
    if (asked.init_priority) {
        Type object = variable.type().element_type();
        /* ([temp.dep]: a specialization's is checked there) */
        bool file_scope = !variable.scope().is_block();
        if (!file_scope || variable.is_thread_local() ||
            (!object.as_class() && !object.is_dependent()))
            return context.ill_formed(effects.at, "ext:gnu_attributes",
                                      "can only use 'init_priority' attribute "
                                      "on file-scope definitions of objects of "
                                      "class type");
    }
    SymbolAttributes of_symbol = asked.without_alignment();
    if (automatic && asked.asks(SymbolRequest::InternalLinkage)) {
        context.warning(context.location(effects.at), "ignored-attributes",
                        "'internal_linkage' attribute on a non-static local "
                        "variable is ignored");
        of_symbol.take_back(SymbolRequest::InternalLinkage);
    }
    if (automatic)
        of_symbol.take_back(SymbolRequest::Uninitialized);
    else if (asked.asks(SymbolRequest::Uninitialized))
        context.warning(context.location(effects.at), "ignored-attributes",
                        "'uninitialized' attribute only applies to local "
                        "variables");
    if (automatic && asked.asm_label &&
        !context.names_register(*asked.asm_label))
        return context.ill_formed(effects.at, "ext:gnu_asm_labels",
                                  "unknown register name '{}' in asm",
                                  *asked.asm_label);
    /* (its register, where it is an operand of an asm) */
    if (automatic)
        of_symbol.asm_label = none_value;
    if (automatic && !(of_symbol == SymbolAttributes()))
        return no_effects(context, effects);
    if (asked.asks_alignment()) {
        /* (a variably sized array's alignment is its element's) */
        Type aligned = variable.type();
        while (aligned.is_variably_sized())
            aligned = aligned.as_array()->element();
        if (Checked checked = strict_enough(
                context, context.location(effects.at), asked, aligned);
            !checked)
            return checked;
    }
    /* [dcl.align]/6: "if any declaration of an entity has an
       alignment-specifier, every defining declaration of that entity shall
       specify an equivalent alignment" */
    SymbolAttributes before = variable.symbol_attributes();
    if (before.alignas_ && !asked.alignas_ && variable.is_defined())
        return context.not_yet(variable.where(), "dcl.align",
                               "a variable declared with and without an "
                               "alignment-specifier");
    if (before.alignas_ && asked.alignas_ &&
        before.alignment != asked.alignment)
        return context.ill_formed(
            effects.at, "dcl.align",
            "redeclaration has different alignment requirement ({} vs {})",
            ModelInteger{.value = asked.alignment},
            ModelInteger{.value = before.alignment});
    variable.add_symbol_attributes(context, asked);
    return done;
}

/* [dcl.ref]/5: a reference's declaration has an initializer, where the
   declaration is not one of those excepted */
Checked VariableRules::reference_initialized(SyntaxElement id, Type type,
                                             bool initialized)
{
    if (!type.as_reference() || initialized)
        return done;
    return context.ill_formed(id, "dcl.ref",
                              "a reference without an initializer");
}

/* [dcl.init]/7: "If a program calls for the default-initialization
   of an object of a const-qualified type T, T shall be a const-default-
   constructible class type or array thereof" */
Checked VariableRules::const_initialized(Context &context, Location at,
                                         Type type,
                                         ConstexprKind constexpr_kind)
{
    if (!type.is_const() || type.is_dependent())
        return done;
    auto class_ = type.element_type().as_class();
    /* (clang names the missing constructor for a class object, not for an
       array of them) */
    /* (one without any is the initialization's to report) */
    if (class_ && type.as_class() &&
        !class_->default_constructor_is_implicit() &&
        !class_->is_const_default_constructible())
        return done;
    if (class_ && type.as_class() && !class_->is_const_default_constructible())
        return context.ill_formed(
            at, "dcl.init",
            "default initialization of an object of const type '{}' "
            "without a user-provided default constructor",
            type);
    /* ([dcl.constexpr]/10 has a constexpr one) */
    if ((!class_ && constexpr_kind != ConstexprKind::Constexpr) ||
        (class_ && !class_->is_const_default_constructible()))
        return context.ill_formed(at, "dcl.init",
                                  "default initialization of an object of "
                                  "const type '{}'",
                                  type);
    return done;
}

Checked VariableRules::constexpr_variable(SyntaxElement id, Type type,
                                          ConstexprSpecifier constexpr_,
                                          bool initialized)
{
    /* [dcl.constexpr]/1: "The consteval specifier shall be applied only
       to the declaration of a function or function template." */
    if (constexpr_.kind == ConstexprKind::Consteval) {
        return context.ill_formed(constexpr_.at, "dcl.constexpr",
                                  "a consteval variable");
    }
    /* [dcl.constexpr]/10: "Such an object shall have literal type and
       shall be initialized" */
    if (constexpr_.kind == ConstexprKind::Constexpr)
        if (Checked literal = InitializationRules(context).literal_type(
                context.location(id), type);
            !literal)
            return literal;
    /* (an object of class type is initialized by its default constructor,
       [dcl.init]/7) */
    Type element = type.element_type();
    if (constexpr_.kind == ConstexprKind::Constexpr && !initialized &&
        !element.as_class() && !type.is_dependent()) {
        return context.ill_formed(
            id, "dcl.constexpr",
            "constexpr variable '{}' must be initialized by a constant "
            "expression",
            context.name(id));
    }
    return done;
}

Analysed<Variable> VariableRules::variable_definition(
    SyntaxElement id, Type type, const DeclSpecifiers &specifiers,
    SyntaxElement initializer, const SymbolAttributes &asked)
{
    Analysed<Variable> defined =
        variable_defined(id, type, specifiers, initializer, asked);
    if (defined && specifiers.placeholder)
        if (Checked kept = deduced_alias(*defined); !kept)
            return kept.failure();
    return defined;
}

/* [basic.def.odr]/1: `id` defined again in its block (clang's words) */
static Failed redefinition(Context &context, SyntaxElement id,
                           Location previous)
{
    Failed failed = context.ill_formed(
        id, "basic.def.odr", "redefinition of '{}'", context.name(id));
    context.note(previous, "previous definition is here");
    return failed;
}

/* [dcl.stc]/1: "If thread_local appears in any declaration of a variable it
   shall be present in all declarations of that entity" (clang's words) */
Checked VariableRules::thread_redeclared(const DeclSpecifiers &specifiers,
                                         SyntaxElement id, Variable earlier)
{
    Name name = context.name(id);
    if (earlier.is_thread_local() && !specifiers.thread_)
        return context.ill_formed(id, "dcl.stc",
                                  "non-thread-local declaration of '{}' "
                                  "follows thread-local declaration",
                                  name);
    if (!earlier.is_thread_local() && specifiers.thread_)
        return context.ill_formed(id, "dcl.stc",
                                  "thread-local declaration of '{}' "
                                  "follows non-thread-local declaration",
                                  name);
    if (specifiers.thread_storage() == earlier.thread_storage())
        return done;
    /* [ext:gnu_thread_local]: nor another kind (clang's words) */
    const char *own = "static";
    const char *before = "dynamic";
    if (specifiers.thread_storage() == ThreadStorage::Dynamic)
        std::swap(own, before);
    return context.ill_formed(
        id, "ext:gnu_thread_local",
        "thread-local declaration of '{}' with {} initialization "
        "follows declaration with {} initialization",
        name, own, before);
}

Analysed<Variable> VariableRules::variable_defined(
    SyntaxElement id, Type type, const DeclSpecifiers &specifiers,
    SyntaxElement initializer, const SymbolAttributes &asked)
{
    ClosureIndex closures = context.next_closure();
    DeducedVariable deduced{.type = type};
    if (type.as_deduced_class() || type.has_placeholder()) {
        auto known = deduced_variable(id, type, specifiers, initializer);
        if (!known)
            return known.failure();
        deduced = *known;
        type = deduced.type;
    }
    const ObjectDeclaration object =
        object_declaration(id, specifiers, initializer, asked);
    if (Checked checked = object_specifiers(object); !checked)
        return checked.failure();
    /* [basic.link]/6: a block-scope extern declaration names a member of
       the innermost enclosing namespace */
    if (object.block && object.extern_) {
        /* (clang's words) */
        if (initializer)
            return context.ill_formed(id, "dcl.init",
                                      "declaration of block scope identifier "
                                      "with linkage cannot have an "
                                      "initializer");
        return block_variable(id, type, specifiers);
    }
    /* [basic.start.main]/3: "A program that declares a variable main at
       global scope ... is ill-formed" */
    MainFunction main(context);
    if (main.names(id))
        return context.ill_formed(id, "basic.start.main",
                                  "a variable named 'main' at global scope");
    auto bounded = variable_bound(object, type);
    if (!bounded)
        return bounded.failure();
    type = *bounded;
    if (Checked checked = object_type(object, type); !checked)
        return checked.failure();
    auto redundant = redundant_redeclaration(object, type);
    if (!redundant)
        return redundant.failure();
    if (*redundant)
        return **redundant;
    /* (a constexpr object is const, [dcl.constexpr]/10) */
    if (object.is_constexpr() && !type.as_reference())
        type = context.qualified(type, {.const_ = true});
    if (Checked checked = initializer_required(object, type); !checked)
        return checked.failure();
    if (Checked checked = rules.parameter_not_redeclared(id); !checked)
        return checked.failure();
    bool automatic = object.block && !object.static_ && !object.extern_ &&
                     !object.specifiers.thread_;
    if (Checked checked = rules.controlling_not_redeclared(id, automatic);
        !checked)
        return checked.failure();
    auto earlier = earlier_variable(object);
    if (!earlier)
        return earlier.failure();
    Analysed<Variable> declared = Failed();
    if (*earlier)
        declared = redeclared_variable(object, type, **earlier);
    else
        declared = first_declared(object, type);
    if (!declared || (*earlier && !object.defines))
        return declared;
    /* (what its other declarations gave it, the definition has) */
    if (object.defines && !object.block)
        context.uses(*declared);
    if (deduced.later) {
        if (Checked checked = expanded(context, *deduced.initial,
                                       deduced.initial->where(), "initializer");
            !checked)
            return checked.failure();
        context.deduced_when_instantiated(*declared, *deduced.later);
        if (InitializationRules::is_direct(initializer))
            context.initialize_directly(*declared);
        context.initialize_variable(*declared, *deduced.initial);
        return declared;
    }
    if (!initializer)
        return default_initialized(object, type, *declared);
    auto initialized =
        initialized_variable(object, type, *declared, deduced.initial);
    if (initialized.diagnosed())
        context.refuse_initializer(*declared);
    /* [abi:closure-types]: "the initializers of inline or templated
       variables" */
    bool constexpr_member =
        declared->is_constexpr() && context.scope().kind() == ScopeKind::Class;
    /* [impl.clang]: and of those of a named module that other units can name */
    bool of_module =
        declared->is_attached_to_module() && !declared->has_internal_linkage();
    if (initialized && (declared->is_inline() || constexpr_member || of_module))
        context.closures_written_in(closures, *declared, 0);
    if (!initialized)
        return initialized.failure();
    return destroyed(id, *declared, object.destruction_omitted);
}

/* [dcl.type.auto.deduct]/2.1: a variable's placeholder is replaced by the
   type deduced from its initializer, analysed once, here */
Analysed<VariableRules::DeducedVariable>
VariableRules::deduced_variable(SyntaxElement id, Type type,
                                const DeclSpecifiers &specifiers,
                                SyntaxElement initializer)
{
    if (type.as_deduced_class()) {
        auto deduced =
            deduced_class_variable(id, type, specifiers, initializer);
        if (!deduced)
            return deduced.failure();
        DeducedVariable known{.type = deduced->replacement,
                              .initial = deduced->initial};
        if (known.type.is_dependent())
            known.later = type;
        return known;
    }
    Restore<Optional<Context::Deducing>> deducing(
        context.deducing,
        Context::Deducing{.name = context.name(id), .scope = context.scope()});
    EnteredScope in_head(context, place.head.value_or(context.scope()));
    auto initial = PlaceholderRules(context).placeholder_initializer(
        id, specifiers.placeholder, initializer);
    if (!initial)
        return initial.failure();
    auto deduced = PlaceholderRules(context).deduced_type(id, type, *initial);
    if (!deduced)
        return deduced.failure();
    /* [dcl.spec.auto]/7: "if the type that replaces the
       placeholder type is not the same in each deduction, the program
       is ill-formed": U, not the variables' types */
    /* ([temp.dep.type]: a dependent one is compared at
       instantiation) */
    if (specifiers.first_deduced && !specifiers.first_deduced->is_dependent() &&
        !deduced->replacement.is_dependent() &&
        !(*specifiers.first_deduced == deduced->replacement))
        return context.ill_formed(
            specifiers.placeholder, "dcl.spec.auto",
            "'auto' deduced as '{}' in declaration of '{}' and deduced "
            "as '{}' in declaration of '{}'",
            *specifiers.first_deduced, context.name(specifiers.first_id),
            deduced->replacement, context.name(id));
    specifiers.first_deduced = deduced->replacement;
    specifiers.first_id = id;
    DeducedVariable known{.type = deduced->completed, .initial = *initial};
    /* [temp.dep.expr]/3: the variable of a type-dependent initializer is
       deduced by each instantiation, from the initializer as it is
       (*this, of the current instantiation, too) */
    auto class_ = known.type.as_class();
    if (known.type.is_dependent() || (class_ && class_->is_pattern()))
        known.later = type;
    return known;
}

VariableRules::ObjectDeclaration VariableRules::object_declaration(
    SyntaxElement id, const DeclSpecifiers &specifiers,
    SyntaxElement initializer, const SymbolAttributes &asked)
{
    Optional<Declaration> owner = context.scope().owner();
    ObjectDeclaration object{
        .id = id,
        .name = context.name(id),
        .initializer = initializer,
        .specifiers = specifiers,
        .block = context.scope().is_block(),
        .static_ = specifiers.storage.kind == StorageClass::Static,
        /* [dcl.link]/8: "A declaration directly contained in a
           linkage-specification is treated as if it contains the extern
           specifier" */
        .extern_ = specifiers.storage.kind == StorageClass::Extern ||
                   (context.linkage_directly() &&
                    context.scope().kind() == ScopeKind::Namespace),
        .inline_ = static_cast<bool>(specifiers.inline_),
        .class_member = owner && owner->as_class(),
        .in_class = initialized_in_class(id),
        .destruction_omitted = asked.asks(SymbolRequest::NoDestroy),
        .imported =
            context.is_windows() && asked.asks(SymbolRequest::Imported)};
    /* [ext:microsoft_declspec]: a dllimport variable without an
       initializer is declared, not defined */
    if (asked.asks(SymbolRequest::Imported) && !initializer && !object.static_)
        object.extern_ = true;
    /* [dcl.pre]/11: "An object declaration, however, is also a definition
       unless it contains the extern specifier and has no initializer";
       [class.static.data]/3: "The declaration of a non-inline static data
       member in its class definition is not a definition" (a constexpr
       one is inline, [dcl.constexpr]/1) */
    object.defines = !object.extern_ || initializer;
    if (place.in_class)
        object.defines = object.has_constexpr() || object.inline_;
    return object;
}

/* the specifiers a variable of this scope may not have */
Checked VariableRules::object_specifiers(const ObjectDeclaration &object)
{
    const DeclSpecifiers &specifiers = object.specifiers;
    /* [dcl.constexpr]/1: "The constexpr specifier shall be applied only to
       the definition of a variable or variable template" */
    if (object.has_constexpr() && !object.defines)
        return context.ill_formed(object.id, "dcl.constexpr",
                                  "constexpr variable declaration must be a "
                                  "definition");
    /* [ext:microsoft_declspec] (clang's words) */
    if (object.imported && object.static_ && !object.class_member)
        return context.ill_formed(object.id, "ext:microsoft_declspec",
                                  "'{}' must have external linkage when "
                                  "declared 'dllimport'",
                                  object.name);
    if (object.imported && specifiers.thread_)
        return context.ill_formed(object.id, "ext:microsoft_declspec",
                                  "'{}' cannot be thread local when declared "
                                  "'dllimport'",
                                  object.name);
    if (object.imported && object.defines && !object.class_member)
        return context.ill_formed(object.id, "ext:microsoft_declspec",
                                  "definition of dllimport data");
    if (!object.block)
        return done;
    /* [dcl.inline]/4: "The inline specifier shall not appear on a block
       scope declaration" */
    if (object.inline_)
        return context.ill_formed(specifiers.inline_, "dcl.inline",
                                  "inline declaration of '{}' not allowed "
                                  "in block scope",
                                  object.name);
    /* [dcl.constinit]/1: "The constinit specifier shall be applied only to a
       declaration of a variable with static or thread storage duration" */
    if (!object.static_ && !object.extern_ && !specifiers.thread_ &&
        specifiers.constinit_)
        return context.ill_formed(specifiers.constinit_, "dcl.constinit",
                                  "local variable cannot be declared "
                                  "'constinit'");
    return done;
}

/* the type with the array bound the declaration gives it: a variable one
   that folds, an earlier declaration's */
Analysed<Type> VariableRules::variable_bound(const ObjectDeclaration &object,
                                             Type type)
{
    SyntaxElement id = object.id;
    /* [ext:clang_vla] a variably sized array is an automatic variable's,
       never initialized (but for a bound that folds): clang's errors */
    if (type.is_variably_sized()) {
        if (!object.block)
            return context.ill_formed(id, "ext:clang_vla",
                                      "variable length array declaration not "
                                      "allowed at file scope");
        if (object.static_)
            return context.ill_formed(id, "ext:clang_vla",
                                      "variable length array declaration "
                                      "cannot have 'static' storage duration");
        if (object.has_constexpr())
            return context.not_yet(id, "ext:clang_vla",
                                   "a constexpr variable length array");
        if (object.initializer) {
            auto array = type.as_array();
            Optional<uint64_t> folded;
            if (array->is_variable() && !array->element().is_variably_sized())
                folded = rules.folded_bound(
                    context.expression(array->variable_bound()));
            if (!folded)
                return context.ill_formed(
                    bound_of(context, type).where(), "ext:clang_vla",
                    "variable-sized object may not be initialized");
            context.extension_warning(
                context.location(id), "gnu-folding-constant",
                "variable length array folded to constant array "
                "as an extension");
            type = context.array_of(array->element(), folded);
        }
    }
    if (object.block && !object.static_ && !object.extern_ &&
        type.element_type().qualifiers().space)
        return context.ill_formed(id, "ext:clang_address_space",
                                  "automatic variable qualified with an "
                                  "address space");
    /* (a name with linkage of such a type) */
    if ((!object.block || object.extern_) && type.is_variably_modified())
        return context.not_yet(id, "ext:clang_vla",
                               "a declaration with linkage of a variably "
                               "modified type");
    /* [dcl.array]/3: "the bound ... can also be omitted ... if the
       declaration is preceded by a declaration of the same entity that
       specifies the bound ... the omitted bound is taken to be the same
       as in that earlier declaration" */
    if (!object.block && type.as_array())
        return earlier_bound(context, id, type, object.is_constexpr());
    return type;
}

/* whether the declaration may be of an object or reference of `type`: what
   its storage class does not allow is reported, and a class `type` is
   instantiated, whose object this defines */
Checked VariableRules::object_type(const ObjectDeclaration &object, Type type)
{
    SyntaxElement id = object.id;
    if (object.class_member && !place.in_class)
        TemplateDeclarationRules(rules).storage_outside_class(
            object.specifiers, *context.scope().owner()->as_class(),
            DeclarationKind::Variable);
    /* [class.static.data]/4: "An inline static data member may be defined
       in the class definition and may specify a
       brace-or-equal-initializer" */
    if (!object.inline_)
        if (Checked checked = in_class_initializer(
                id, type, object.specifiers.constexpr_, object.initializer);
            !checked)
            return checked;
    /* [temp.inst]/2: only a definition needs the class complete (an
       extern declaration of a specialization's object instantiates
       nothing: an explicit specialization may still follow) */
    if (object.defines)
        if (Checked made =
                TemplateRules(context).complete(type, context.location(id));
            !made)
            return made;
    /* [basic.def]/5: "In the definition of an object, the type of that
       object shall not be an incomplete type" */
    /* (an array's bound may come from its initializer, [dcl.array]/7:
       the initialization decides) */
    /* (clang constructs one by constructors declared for that space alone) */
    if (auto c = type.element_type().as_class();
        object.defines && c && type.element_type().qualifiers().space &&
        !c->is_aggregate() && !type.is_instantiation_dependent())
        return context.not_yet(id, "ext:clang_address_space",
                               "an object of a class with constructors in an "
                               "address space");
    bool bound_to_come =
        (object.initializer || bound_at_instantiation(context, id)) &&
        type.is_array_of_unknown_bound() && type.element_type().is_complete();
    /* ([impl.clang]: of void in a declaration too, which no definition can
       complete) */
    if ((object.defines || type.is_void()) && !type.is_complete() &&
        !type.is_instantiation_dependent() && !bound_to_come)
        return incomplete_variable(id, type);
    /* [basic.types]/8: void is no object type, of a declaration either */
    if (type.is_void())
        return incomplete_variable(id, type);
    if (type.is_scalable() && (!object.block || object.static_))
        return context.ill_formed(id, "impl.clang",
                                  "non-local variable with sizeless type '{}'",
                                  type);
    if (Checked checked = not_abstract(context, context.location(id), type,
                                       AbstractUse::Variable);
        !checked)
        return checked;
    /* [dcl.ref]/5: "The declaration of a reference shall contain an
       initializer ... except when the declaration contains an explicit
       extern specifier ..., is a class member ... declaration within a
       class definition" */
    bool excepted = object.extern_ ||
                    (place.in_class && !object.has_constexpr()) ||
                    object.in_class;
    return reference_initialized(id, type, object.initializer || excepted);
}

/* [depr.static.constexpr]/1: "For compatibility with prior C++
   International Standards, a constexpr static data member may be
   redundantly redeclared outside the class with no initializer": the
   member, when the declaration is one, defined outside its class from here on
   (unless `inline`) */
Analysed<Optional<Variable>>
VariableRules::redundant_redeclaration(const ObjectDeclaration &object,
                                       Type type)
{
    if (!object.class_member || place.in_class || object.initializer)
        return Optional<Variable>();
    auto previous = context.scope().find(object.name);
    if (!previous)
        return Optional<Variable>();
    auto earlier = previous->as_variable();
    if (!earlier || !earlier->is_constexpr() ||
        !(type.is_const() || object.is_constexpr()))
        return Optional<Variable>();
    if (Checked checked = constinit_redeclared(
            context, object.specifiers.constinit_, object.id, *earlier, false);
        !checked)
        return checked.failure();
    if (!object.inline_)
        context.define_outside(*earlier, false);
    return earlier;
}

/* [dcl.init]/7, [dcl.constexpr]/10, [class.static.data]/4: whether the
   declaration has the initializer it needs, and none beside its class's */
Checked VariableRules::initializer_required(const ObjectDeclaration &object,
                                            Type type)
{
    SyntaxElement id = object.id;
    /* [class.static.data]/4: a member initialized in its class "shall
       still be defined in a namespace scope if it is odr-used in the
       program and the namespace scope definition shall not contain an
       initializer" (a constexpr one is defined in its class) */
    if (object.in_class && object.initializer) {
        Variable earlier = *context.scope().find(object.name)->as_variable();
        if (!earlier.is_defined()) {
            Failed failed = context.ill_formed(
                id, "class.static.data",
                "static data member '{}' already has an initializer",
                earlier.name());
            context.note(earlier.initializer()->where(),
                         "previous initialization is here");
            return failed;
        }
    }
    /* (a dependent type's is judged at instantiation; a static data member
       defined after its initializer in the class has that one) */
    ConstexprSpecifier constexpr_ = object.specifiers.constexpr_;
    bool initialized = object.initializer || object.in_class;
    if (object.defines && !initialized)
        if (Checked checked = const_initialized(context, context.location(id),
                                                type, constexpr_.kind);
            !checked)
            return checked;
    return constexpr_variable(id, type, constexpr_, initialized);
}

/* [basic.link], [basic.scope.declarative]/4: the variable the declaration
   declares again, made visible here when only a block-scope declaration has
   named it, or none when it introduces its name */
Analysed<Optional<Variable>>
VariableRules::earlier_variable(const ObjectDeclaration &object)
{
    SyntaxElement id = object.id;
    auto introduced = context.scope().introduction(object.name);
    auto previous = context.scope().find(object.name);
    /* [basic.scope.hiding]/2: the variable's name hides a class's or
       enumeration's */
    if (previous && (previous->as_class() || previous->as_enumeration())) {
        introduced = none_value;
        previous = none_value;
    }
    if (introduced && introduced->kind() == DeclarationKind::Using &&
        !LookupEntry(*introduced).target().as_data_member()) {
        if (object.block && LookupEntry(*introduced).is_block_declaration()) {
            if (!object.static_ && !object.extern_ &&
                !object.specifiers.thread_ &&
                NameLookup::placeholder_again(
                    context, object.name, context.location(id),
                    LookupEntry(*introduced).target()))
                return Optional<Variable>();
            return redefinition(context, id, introduced->where());
        }
        /* [dcl.link]/7: "Two declarations for a variable with C language
           linkage with the same name ... that appear in different namespace
           scopes refer to the same variable" */
        Declaration target = LookupEntry(*introduced).target();
        if (object.block || !context.c_linkage() || !target.as_variable() ||
            !target.has_c_language_linkage())
            return using_conflict(context, context.location(id),
                                  LookupEntry(*introduced));
        previous = target;
    }
    /* [basic.link]/6: a variable a block-scope declaration first
       declared: this declaration introduces its name */
    if (!previous && !object.block && !object.class_member)
        if (auto hidden =
                context.hidden_variable(context.scope(), object.name)) {
            context.reveal(*hidden);
            previous = *hidden;
        }
    if (!previous)
        return Optional<Variable>();
    auto earlier = previous->as_variable();
    /* [basic.scope.declarative]/4 */
    if (!earlier)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* (a block's variable is declared once: [basic.def.odr]/1) */
    if (object.block && !object.static_ && !object.extern_ &&
        !object.specifiers.thread_ &&
        NameLookup::placeholder_again(context, object.name,
                                      context.location(id), *earlier))
        return Optional<Variable>();
    if (object.block)
        return redefinition(context, id, earlier->where());
    /* [class.static.data]/3: a static data member is declared once in
       its class ([class.mem]/5), defined once out of it */
    if (place.in_class)
        return context.ill_formed(id, "class.mem", "a member declared twice");
    return earlier;
}

/* `earlier` declared again (it keeps the first declaration's linkage:
   [basic.link]/3.2's "not ... previously declared to have external
   linkage") */
Analysed<Variable>
VariableRules::redeclared_variable(const ObjectDeclaration &object, Type type,
                                   Variable earlier)
{
    SyntaxElement id = object.id;
    /* [dcl.inline]/5: "If a definition of a function or variable is
       reachable at the point of its first declaration as inline, the
       program is ill-formed" */
    if (object.inline_ && !earlier.is_inline() && earlier.is_defined())
        return context.ill_formed(id, "dcl.inline",
                                  "inline declaration of '{}' follows "
                                  "non-inline definition",
                                  Declaration(earlier));
    if (Checked checked = constinit_redeclared(
            context, object.specifiers.constinit_, id, earlier, object.defines);
        !checked)
        return checked.failure();
    if (Checked checked = thread_redeclared(object.specifiers, id, earlier);
        !checked)
        return checked.failure();
    auto again = variable_redeclaration(id, earlier, type,
                                        object.static_ && !object.class_member,
                                        object.defines, object.has_constexpr());
    if (!again)
        return again;
    if (object.inline_)
        context.declare_inline(*again, true);
    if (!object.defines)
        return again;
    if (object.is_constexpr())
        context.declare_constexpr(*again);
    if (object.class_member && !object.inline_)
        context.define_outside(*again, static_cast<bool>(object.initializer));
    return again;
}

/* [basic.scope.pdecl]/1: "The point of declaration for a name is
   immediately after its complete declarator and before its initializer":
   the initializer may name the variable */
Analysed<Variable>
VariableRules::first_declared(const ObjectDeclaration &object, Type type)
{
    const DeclSpecifiers &specifiers = object.specifiers;
    bool automatic = object.block && !object.static_;
    /* [ext:gnu_thread_local]: __thread implies nothing, nor does
       __declspec(thread) */
    if (automatic && specifiers.thread_ &&
        !specifiers.thread_.is(StandardKeyword::ThreadLocal))
        return context.ill_formed(specifiers.thread_, "ext:gnu_thread_local",
                                  "'{}' variables must have global storage",
                                  rules.thread_word(specifiers.thread_));
    /* [basic.stc.static]/1: a variable of namespace scope, or one
       declared static, has static storage duration; [basic.stc.auto]/1:
       another of block scope, automatic; [dcl.stc]/3: "When thread_local is
       applied to a variable of block scope the storage-class-specifier
       static is implied if no other storage-class-specifier appears in the
       decl-specifier-seq" */
    StorageDuration duration = StorageDuration::Static;
    if (automatic && !specifiers.thread_)
        duration = StorageDuration::Automatic;
    /* [basic.link]/3.2: "a non-template variable of non-volatile
       const-qualified type" has internal linkage, unless declared extern,
       inline or in a module interface unit; a static data member is of its
       class's linkage, not of static's: [basic.link]/5, in its class or
       defined out of it */
    bool const_internal = type.is_const() && !type.is_volatile() &&
                          !object.extern_ && !object.inline_ &&
                          context.const_is_internal();
    bool shared = !object.block && !object.class_member && !object.static_ &&
                  !const_internal;
    if (shared)
        if (Checked checked =
                LinkageRules(context).c_conflict(object.id, object.name, false);
            !checked)
            return checked.failure();
    Variable made = context.declare_variable(
        context.location(object.id), object.name, type,
        {.duration = duration,
         .constexpr_ = object.is_constexpr(),
         .internal = (object.static_ || const_internal) && !object.block &&
                     !object.class_member,
         .defined = object.defines,
         .inline_ = object.inline_,
         .constinit_ = static_cast<bool>(specifiers.constinit_),
         .thread_ = specifiers.thread_storage()});
    if (object.block && !object.extern_)
        context.local_declared(made);
    if (shared) {
        /* (reported: the variable is declared all the same) */
        if (object.defines)
            (void)LinkageRules(context).c_redefinition(object.id, made);
        LinkageRules(context).c_declared(made);
    }
    return made;
}

/* [dcl.constexpr]/10, [dcl.constinit]/2: `value` is as constant as the
   variable it initializes asks */
Checked VariableRules::constant_enough(InitializationRules &initialization,
                                       const ObjectDeclaration &object,
                                       Variable variable, Expression value)
{
    if (Checked checked = initialization.check_constexpr(
            context.location(object.id), variable, value);
        !checked)
        return checked;
    return initialization.check_constinit(constinit_place(object, variable),
                                          variable, value);
}

/* where the declaration's constinit is */
Location VariableRules::constinit_place(const ObjectDeclaration &object,
                                        Variable variable)
{
    if (object.specifiers.constinit_)
        return context.location(object.specifiers.constinit_);
    return variable.where();
}

/* [dcl.init]/12: "If no initializer is specified for an object, the
   object is default-initialized." (/7: an object of class type by its
   default constructor) */
Analysed<Variable>
VariableRules::default_initialized(const ObjectDeclaration &object, Type type,
                                   Variable variable)
{
    SyntaxElement id = object.id;
    if (!object.defines || object.extern_ || object.in_class ||
        type.is_dependent() || type.as_reference())
        return variable;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .written = id});
    auto made =
        initialization.default_initialize(id, context.location(id), type);
    /* (a recovery point: the variable is declared all the same) */
    if (made.diagnosed())
        return variable;
    if (!made)
        return made.failure();
    /* (a constexpr or constinit one without anything to do but its
       members' implicit construction, which has to be constant: the
       rest have their value from its zero-initialization, which it is
       given in static storage and no member is without in automatic) */
    Optional<Expression> value = *made;
    if (!value && type.element_type().as_class() &&
        (variable.is_constexpr() || variable.is_constinit()))
        value = Expression(new (context) ValueInitialized(id, type));
    if (value) {
        if (Checked checked =
                constant_enough(initialization, object, variable, *value);
            !checked)
            return checked.failure();
        context.initialize_variable(variable, *value);
    }
    return destroyed(id, variable, object.destruction_omitted);
}

/* [dcl.init]: the variable initialized by its initializer, or by `deduced`,
   the initializer its type was deduced from */
Checked VariableRules::initialized_variable(const ObjectDeclaration &object,
                                            Type type, Variable variable,
                                            Optional<Expression> deduced)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable,
                  .written = object.id,
                  .constant_context = object.is_constexpr() && !object.block &&
                                      !object.class_member});
    if (type.as_class() &&
        variable.storage_duration() != StorageDuration::Automatic &&
        !type.is_dependent())
        initialization.fills_flexible_array();
    uint32_t binaries = context.binary_count();
    /* (a deduced variable's initializer is analysed already: the forms
       deduction takes, = E and (E), copy-initialize it here) */
    Analysed<Expression> value = [&] {
        EnteredScope in_head(context, place.head.value_or(context.scope()));
        Restore<bool> constant(context.within.constant_initializer,
                               object.is_constexpr() || object.class_member);
        return initial_value(initialization, type, deduced, object.initializer);
    }();
    if (!value) {
        /* (uses of an array left without a bound are no errors) */
        if (type.as_array() && !type.is_complete())
            context.declarator_refused(object.id);
        if (value.diagnosed() && !type.as_reference() &&
            initialization.refused_conversion())
            context.refuse_constant(variable);
        if (value.diagnosed())
            initialization.check_omitted_elements(
                variable, constinit_place(object, variable));
        return value.failure();
    }
    if (Checked checked =
            expanded(context, *value, value->where(), "initializer");
        !checked)
        return checked.failure();
    /* [dcl.array]/7, [dcl.init.string]/1, [dcl.init.aggr]/9: an array of
       unknown bound has the bound its initializer gives it */
    if (auto array = type.as_array();
        array && !array->has_bound() && value->type().as_array())
        context.complete_variable_type(
            variable, context.qualified(value->type(), type.qualifiers()));
    /* [dcl.constexpr]/10: "the full-expression of the initialization shall
       be a constant expression" */
    if (Checked checked =
            constant_enough(initialization, object, variable, *value);
        !checked)
        return checked;
    if (!variable.is_constexpr() && context.binary_count() != binaries)
        initialization.check_full_expression(*value);
    context.initialize_variable(variable, *value);
    DanglingRules(context).initialized(variable, *value);
    return initialization.fold_static_member(variable, *value);
}

/* [class.dtor]/15: a variable's definition potentially invokes its
   destructor (clang: checked after its initialization) */
Analysed<Variable> VariableRules::destroyed(SyntaxElement id, Variable defined,
                                            bool omitted)
{
    Type element = defined.type().element_type();
    /* [ext:gnu_thread_local] (clang's words) */
    if (auto c = element.as_class();
        c && c->has_nontrivial_destructor() &&
        defined.thread_storage() == ThreadStorage::Static)
        return context.ill_formed(id, "ext:gnu_thread_local",
                                  "type of thread-local variable has "
                                  "non-trivial destruction");
    omitted = omitted || defined.asks(SymbolRequest::NoDestroy);
    /* ([impl.clang]: nor is one of a class with an error in it destroyed) */
    if (auto c = element.as_class(); c && !omitted && !c->has_lost_members())
        if (Checked checked = AccessRules(context).destructor_accessible(
                id, *c, AccessRules::Destroyed::Variable);
            !checked && checked.failure().why != Failure::Diagnosed)
            return checked.failure();
    /* (a recovery point: it is reported, the variable declared) */
    return defined;
}

/* [class.static.data]/4: whether `id` is a static data member whose
   declaration in its class has the initializer */
bool VariableRules::initialized_in_class(SyntaxElement id)
{
    Optional<Declaration> owner = context.scope().owner();
    if (!owner || !owner->as_class() || place.in_class)
        return false;
    auto previous = context.scope().find(context.name(id));
    if (!previous)
        return false;
    auto earlier = previous->as_variable();
    return earlier && earlier->initializer();
}

/* [class.static.data]/4: "If a non-volatile non-inline const static data
   member is of integral or enumeration type, its declaration in the class
   definition can specify a brace-or-equal-initializer"; /3: an inline
   (constexpr) one may have one too; another is initialized out of line */
Checked VariableRules::in_class_initializer(SyntaxElement id, Type type,
                                            ConstexprSpecifier constexpr_,
                                            SyntaxElement initializer)
{
    if (!place.in_class || !initializer ||
        constexpr_.kind != ConstexprKind::None)
        return done;
    return initialized_in_its_class(context.location(id), type);
}

/* ... of `type`, a dependent one judged at instantiation ([temp.res]/8) */
Checked VariableRules::initialized_in_its_class(Location at, Type type)
{
    if (type.is_dependent())
        return done;
    if (!type.is_const())
        return context.ill_formed(at, "class.static.data",
                                  "non-const static data member must be "
                                  "initialized out of line");
    /* (before C++11 any const one of integral type, and by
       [ext:gnu_static_float_init] of floating-point type) */
    if (!context.has(LanguageFeature::GeneralizedConstantExpressions) &&
        type.is_arithmetic())
        return done;
    if (type.is_volatile())
        return context.ill_formed(at, "class.static.data",
                                  "static const volatile data member must be "
                                  "initialized out of line");
    if (!type.is_integral() && !type.is_enumeration())
        return context.ill_formed(at, "class.static.data",
                                  "in-class initializer for static data "
                                  "member of type '{}' requires 'constexpr' "
                                  "specifier",
                                  type);
    return done;
}

/* the initialization of a variable: of a deduced one, its initializer
   analysed already */
static Analysed<Expression> initial_value(InitializationRules &initialization,
                                          Type type,
                                          Optional<Expression> analysed,
                                          SyntaxElement initializer)
{
    /* (as written, for the instantiation that deduces the type again) */
    if (analysed && analysed->is_type_dependent())
        return *analysed;
    if (analysed)
        return initialization.initialize_deduced(
            type, *analysed, InitializationRules::is_direct(initializer));
    return initialization.initialize(type, initializer);
}

/* [dcl.array]/8: whether the array of unknown bound `id` declares again is a
   template's static data member whose initializer in the class is
   dependent: its bound is each instantiation's */
static bool bound_at_instantiation(Context &context, SyntaxElement id)
{
    auto previous = context.scope().find(context.name(id));
    if (!previous)
        return false;
    auto earlier = previous->as_variable();
    return earlier && earlier->type().is_array_of_unknown_bound() &&
           earlier->initializer();
}

/* [dcl.array]/3: `type`, a namespace-scope array, or the earlier
   declaration's when `type` is of unknown bound of the same element (another element is left
   to variable_redeclaration's [basic.link]/11) */
static Type earlier_bound(Context &context, SyntaxElement id, Type type,
                          bool constexpr_)
{
    auto array = type.as_array();
    if (array->states_bound())
        return type;
    auto previous = context.scope().find(context.name(id));
    if (!previous)
        return type;
    auto earlier = previous->as_variable();
    if (!earlier)
        return type;
    auto earlier_array = earlier->type().as_array();
    if (!earlier_array || !earlier_array->states_bound())
        return type;
    Type element = array->element();
    /* ([depr.static.constexpr]/1: its const is the specifier's,
       [dcl.constexpr]/6, not yet in the type) */
    if (constexpr_ && earlier->is_constexpr())
        element = context.qualified(element, {.const_ = true});
    if (!same_declared_type(context, earlier_array->element(), element))
        return type;
    return earlier->type();
}

/* [dcl.constinit]/1: "If the specifier is applied to any declaration of a
   variable, it shall be applied to the initializing declaration."  (The
   other way round clang only warns, as the constinit one is reachable) */
static Checked constinit_redeclared(Context &context, SyntaxElement constinit_,
                                    SyntaxElement id, Variable earlier,
                                    bool defines)
{
    if (constinit_ && !earlier.is_constinit()) {
        if (earlier.is_defined() || earlier.initializer()) {
            Failed failed = context.ill_formed(
                constinit_, "dcl.constinit",
                "'constinit' specifier added after initialization of variable");
            context.note(earlier.where(), "add the 'constinit' specifier to "
                                          "the initializing declaration here");
            return failed;
        }
        context.declared_constinit(earlier);
    } else if (!constinit_ && defines && earlier.is_constinit()) {
        context.extension_warning(
            context.location(id), "missing-constinit",
            "'constinit' specifier missing on initializing "
            "declaration of '{}'",
            earlier.name());
        context.note(earlier.where(), "variable declared constinit here");
    }
    return done;
}

/* [basic.link]/11, [temp.over.link]/5: one type; a dependent expression in
   it written again (a static data member's definition outside its class
   template) is another node */
static bool same_declared_type(Context &context, Type earlier, Type later)
{
    if (earlier == later)
        return true;
    return later.is_dependent() && TemplateRules(context).equivalent(
                                       earlier, later) == Equivalence::Same;
}

/* [basic.link]/11: "declarations for an array object can specify array types
   that differ by the presence or absence of a major array bound" */
bool VariableRules::differ_in_bound(Type earlier, Type later)
{
    auto before = earlier.as_array();
    auto now = later.as_array();
    return before && now && before->states_bound() != now->states_bound() &&
           same_declared_type(context, before->element(), now->element());
}

/* [basic.def]/2: a declaration of a namespace-scope variable declared
   before, as the same variable (the one declared first) */
Analysed<Variable>
VariableRules::variable_redeclaration(SyntaxElement id, Variable earlier,
                                      Type type, bool static_, bool defines,
                                      bool constexpr_)
{
    /* [dcl.stc]/6: "each declaration declaring the same variable name ...
       shall imply the same linkage": static after one that is not, or none
       after static but for extern ([basic.link]/3.1, /4) */
    /* (an unnamed namespace's has internal linkage all the same) */
    if (static_ && !earlier.has_internal_linkage())
        return context.ill_formed(id, "dcl.stc",
                                  "a static declaration after a non-static "
                                  "one");
    /* (a const one implies internal linkage itself: [basic.link]/3.2) */
    bool implies_internal = static_ || (type.is_const() && !type.is_volatile());
    if (earlier.declared_internal() && !implies_internal && defines)
        return context.ill_formed(id, "dcl.stc",
                                  "a non-static declaration after a static "
                                  "one");
    /* [basic.link]/11: "the types specified by all declarations referring
       to a given variable or function shall be identical, except that
       declarations for an array object can specify array types that
       differ by the presence or absence of a major array bound" */
    if (!same_declared_type(context, earlier.type(), type)) {
        if (!differ_in_bound(earlier.type(), type))
            return context.ill_formed(id, "basic.link",
                                      "a variable redeclared with another "
                                      "type");
        if (type.as_array()->states_bound()) {
            context.complete_variable_type(earlier, type);
            context.gains_definition(earlier, context.location(id));
        }
    }
    if (Checked again = redeclared_in_module(context, id, earlier); !again)
        return again.failure();
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any variable" */
    if (defines && earlier.is_defined())
        return context.ill_formed(id, "basic.def.odr",
                                  "redefinition of a variable");
    if (defines) {
        /* [dcl.constexpr]/1: a static data member any declaration of which
           is constexpr is inline, since C++17 */
        bool member = context.has(LanguageFeature::InlineVariables) &&
                      earlier.scope().owner() &&
                      earlier.scope().owner()->as_class();
        context.define_variable(earlier, context.location(id),
                                member && constexpr_);
    }
    return earlier;
}

} // namespace cplusplus::sema

} // extern "C++"
