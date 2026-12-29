/*
 * function-name.cpp: [ext:clang_predefined_names] a function's name, and the
 * signature clang prints for __PRETTY_FUNCTION__: "int ns::S::g(int) const",
 * "static void ns::S::h()", "virtual int B::v()", of a specialization the
 * declaration as written and then the arguments, "T tr(T) [T = int]".  The
 * return and parameter types are the declaration's as written
 * (written-signature.cpp); the function's scope names its classes'
 * specializations ("ns::C<int>"), a lambda's
 * "f(int)::(lambda)::operator()(int) const"; then the template arguments of
 * the enclosing specializations, outermost first.  A type in the arguments
 * is canonical: a class's trailing arguments equal to their defaults left
 * out, an inline namespace left out where it is redundant, and an
 * instantiated specialization's preferred_name typedef.
 */
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :context;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

void append_function_name(Context &context, DiagnosticText &out, Declaration in)
{
    auto function = in.as_function();
    if (!function) {
        context.append_name(out, in.name());
        return;
    }
    if (auto owner = function->member_of()) {
        /* [impl.clang]: an inherited constructor's name is its base's */
        if (function->inherited_from())
            owner = function->original_constructor().member_of();
        if (function->is_constructor()) {
            context.append_name(out, owner->name());
            return;
        }
        if (function->name().is_destructor()) {
            out.append("~");
            context.append_name(out, owner->name());
            return;
        }
    }
    context.append_name(out, function->name());
    context.append_conversion_type(out, *function);
}

/* the class template arguments a specialization's members are printed
   with: none of an explicit specialization or a pattern */
static Optional<Specialization> instantiated_arguments(Class c)
{
    if (c.explicitly() == Explicitly::Specialized || !c.instantiation_pattern())
        return none_value;
    /* (the primary template's parameters and the specialization's
       arguments, a partial specialization's instance too) */
    return c.specialization();
}

/* what __PRETTY_FUNCTION__ names the classes, enumerations and scopes by */
class PrettyNames final : public TypeNaming
{
  public:
    /* (`keyed`: a class or enumeration after its key, "struct S") */
    PrettyNames(Context &context, bool keyed) : context(context), keyed(keyed)
    {
    }
    void append(DiagnosticText &out, Declaration named) const override;
    void append_scope(DiagnosticText &out, Declaration scope) const override
    {
        append_named(out, scope);
    }
    void append_referent(DiagnosticText &out, Type type, ConstantValue value,
                         Declaration named, bool nested) const override;
    /* "name" or "name<args>" of a class, with no scope */
    void append_class(DiagnosticText &out, Class c) const;
    /* the scopes `d` is a member of as the arguments' types name them */
    void append_scopes(DiagnosticText &out, Declaration d) const;
    /* (`typed`: a value with its type) */
    void append_argument(DiagnosticText &out, Specialization s, uint32_t i,
                         bool typed) const;
    void append_arguments(DiagnosticText &out, Specialization s, uint32_t count,
                          Optional<bool> pack_typed) const;

  private:
    Context &context;
    bool keyed;
    void append_named(DiagnosticText &out, Declaration named) const;
    bool preferred_name(DiagnosticText &out, Class c) const;
};

/* [impl.clang]: whether an argument written out is still left out when it is
   the default of type `written`: one that has the template's parameters as
   whole types, pointees, referred types or arguments of template-ids.  Of any
   other (typename A<T>::type) it is printed, and nothing is instantiated for
   it */
static bool is_compared_default(const Context &context, Type written)
{
    if (!written.is_dependent() || written.as_template_parameter())
        return true;
    if (auto pointer = written.as_pointer())
        return is_compared_default(context, pointer->pointee());
    if (auto reference = written.as_reference())
        return is_compared_default(context, reference->referred());
    if (auto member = written.as_member_pointer())
        return is_compared_default(context, member->member_type());
    auto named = written.dependent_specialization();
    if (!named)
        return false;
    for (uint32_t i = 0; i < named->argument_count(); i++) {
        TemplateArgument argument = named->argument(i);
        if (argument.kind == TemplateArgumentKind::Type) {
            if (!is_compared_default(context, named->argument_type(i)))
                return false;
        } else if (argument.kind != TemplateArgumentKind::Value &&
                   argument.kind != TemplateArgumentKind::Template) {
            return false;
        }
    }
    return true;
}

static bool is_compared_default(const Context &context,
                                const TemplateParameter &parameter)
{
    if (parameter.kind == TemplateParameterKind::Type)
        return is_compared_default(context,
                                   context.bound_type(parameter.default_type));
    if (parameter.kind != TemplateParameterKind::NonType ||
        !parameter.default_value)
        return true;
    Expression value = context.expression(*parameter.default_value);
    return value.kind() == ExpressionKind::TemplateParameterValue ||
           !value.is_value_dependent();
}

/* [temp.arg]/4 with [impl.clang]: the arguments of `s` printed: those
   before the trailing ones that the first template-id naming it left out, or
   that are the parameters' default template-arguments for the arguments
   before them.  An explicit
   specialization's are written: all of them */
static uint32_t shown_arguments(Context &context, Specialization s)
{
    uint32_t shown = s.argument_count();
    Template of = s.of();
    auto c = s.declaration().as_class();
    if ((c && c->explicitly() == Explicitly::Specialized) ||
        shown != of.parameter_count())
        return shown;
    OwnedArray<TemplateArgument> arguments;
    for (uint32_t i = 0; i < shown; i++)
        arguments.append(s.argument(i));
    auto left_out = s.left_out();
    if (left_out)
        shown -= *left_out;
    while (shown > 0) {
        /* (one no template-id names, of a deduced class: compared) */
        if (left_out && !is_compared_default(context, of.parameter(shown - 1)))
            break;
        bool same = false;
        {
            /* (one invalid with these arguments is no default) */
            Deeper unevaluated(context.within.unevaluated);
            Diagnostics::Trap trap(context);
            auto made = TemplateRules(context).default_argument(
                of, shown - 1, {arguments.data(), shown - 1});
            same = !trap.sprung() && made && *made &&
                   **made == arguments[shown - 1];
            trap.answered();
        }
        if (!same)
            break;
        shown--;
    }
    return shown;
}

uint32_t DefaultsLeftOut::count(Specialization s) const
{
    return shown_arguments(context, s);
}

/* clang: "&n::x", an array "n::a" that became a pointer to its first element,
   a reference's "n::x"; without the scopes in an object and before a
   subobject's designator, "&x.a[1]" */
void PrettyNames::append_referent(DiagnosticText &out, Type type,
                                  ConstantValue value, Declaration named,
                                  bool nested) const
{
    if (type.as_member_pointer()) {
        out.append("&");
        if (!nested) {
            append(out, named);
            return;
        }
        append_class(out, *named.scope().owner()->as_class());
        out.append("::");
        context.append_name(out, named.name());
        return;
    }
    auto pointer = type.as_pointer();
    Optional<Type> referred;
    if (pointer)
        referred = pointer->pointee();
    else if (auto reference = type.as_reference())
        referred = reference->referred();
    ConstantAddress address = ConstantAddress::from_value(value.low);
    auto variable = named.as_variable();
    Optional<Type> root;
    if (variable)
        root = variable->type().without_reference();
    bool whole = true;
    bool decayed = false;
    if (root && referred && !referred->is_void()) {
        whole = !address.offset() && !address.is_past_end() &&
                same_object_type(*root, *referred);
        auto array = root->as_array();
        decayed = !nested && pointer && array && !address.offset() &&
                  !address.is_past_end() &&
                  same_object_type(array->element(), *referred);
    }
    if (pointer && !decayed)
        out.append("&");
    if (!nested && (whole || decayed)) {
        append(out, named);
        return;
    }
    context.append_name(out, named.name());
    if (!whole)
        append_designator(context, out, *root,
                          {.offset = address.offset(), .type = *referred},
                          address.is_past_end(), address.union_path());
}

void PrettyNames::append_argument(DiagnosticText &out, Specialization s,
                                  uint32_t i, bool typed) const
{
    TemplateArgument argument = s.argument(i);
    switch (argument.kind) {
    case TemplateArgumentKind::Type:
    case TemplateArgumentKind::DependentTemplate:
        context.append_type(out, s.argument_type(i));
        break;
    case TemplateArgumentKind::Value: {
        Type type = s.argument_type(i);
        if (type.is_integral() || type.as_enumeration()) {
            context.append_integral_argument(out, s.argument_value(i), type,
                                             typed);
            break;
        }
        context.append_other_argument(out, s, i);
        break;
    }
    case TemplateArgumentKind::Expression:
        out.append("<expr>");
        break;
    case TemplateArgumentKind::Template:
        append(out, s.argument_template(i));
        break;
    case TemplateArgumentKind::Pack: {
        Specialization elements = s.elements(i);
        out.append("<");
        append_arguments(out, elements, elements.argument_count(), typed);
        out.append(">");
        break;
    }
    }
    if (argument.expansion)
        out.append("...");
}

/* the first `count` arguments of `s`, a pack's elements among them */
void PrettyNames::append_arguments(DiagnosticText &out, Specialization s,
                                   uint32_t count,
                                   Optional<bool> pack_typed) const
{
    bool first = true;
    for (uint32_t i = 0; i < count; i++) {
        if (s.argument(i).kind == TemplateArgumentKind::Pack &&
            !s.elements(i).argument_count())
            continue;
        if (!first)
            out.append(", ");
        first = false;
        bool typed = pack_typed.value_or(false);
        if (!pack_typed)
            typed = s.typed_argument(i);
        if (s.argument(i).kind == TemplateArgumentKind::Pack)
            append_arguments(out, s.elements(i), s.elements(i).argument_count(),
                             typed);
        else
            append_argument(out, s, i, typed);
    }
}

void PrettyNames::append_class(DiagnosticText &out, Class c) const
{
    if (c.name() != Name(0))
        context.append_name(out, c.name());
    else if (c.is_closure())
        out.append("(lambda)");
    else if (c.key() == ClassKey::Union)
        out.append("(unnamed union)");
    else
        out.append("(unnamed struct)");
    if (auto s = c.specialization()) {
        out.append("<");
        append_arguments(out, *s, shown_arguments(context, *s), none_value);
        out.append(">");
    }
}

void PrettyNames::append_scopes(DiagnosticText &out, Declaration d) const
{
    auto owner = d.scope().owner();
    if (!owner)
        return;
    if (auto space = owner->as_namespace()) {
        /* (an inline namespace is redundant where its enclosing
           namespace's own names have no other entity of the next one's) */
        if (space->is_inline() && d.name() != Name(0)) {
            Scope outer = owner->scope();
            auto found = context.lookup_in(outer, d.name()).first();
            if (!found || found->index() == d.index()) {
                /* the scopes around the inline namespace, named for d */
                append_scopes(out, *owner);
                return;
            }
        }
        append_scopes(out, *owner);
        if (owner->name() != Name(0))
            context.append_name(out, owner->name());
        else
            out.append("(anonymous namespace)");
        out.append("::");
        return;
    }
    if (auto c = owner->as_class()) {
        append_scopes(out, *owner);
        append_class(out, *c);
        out.append("::");
    }
}

/* a preferred_name of its template that denotes it, once the
   specialization is instantiated: the typedef-name the attribute names
   which is one for it */
bool PrettyNames::preferred_name(DiagnosticText &out, Class c) const
{
    auto specialization = c.specialization();
    if (!specialization || !c.is_defined() ||
        c.explicitly() == Explicitly::Specialized)
        return false;
    auto found = context.preferred_name(specialization->of().origin(),
                                        Type::of_class(c));
    if (!found)
        return false;
    append_scopes(out, *found);
    context.append_name(out, found->name());
    return true;
}

static const char *class_key(ClassKey key)
{
    switch (key) {
    case ClassKey::Class:
        return "class ";
    case ClassKey::Struct:
        return "struct ";
    case ClassKey::Union:
        return "union ";
    }
    return "";
}

void PrettyNames::append(DiagnosticText &out, Declaration named) const
{
    if (keyed) {
        if (auto c = named.as_class())
            out.append(class_key(c->key()));
        else if (named.as_enumeration())
            out.append("enum ");
    }
    append_named(out, named);
}

void PrettyNames::append_named(DiagnosticText &out, Declaration named) const
{
    if (auto c = named.as_class()) {
        if (preferred_name(out, *c))
            return;
        append_scopes(out, named);
        if (named.name() == Name(0) && !c->specialization())
            context.append_unnamed(out, named);
        else
            append_class(out, *c);
        return;
    }
    append_scopes(out, named);
    if (named.name() != Name(0))
        context.append_name(out, named.name());
    else
        context.append_unnamed(out, named);
}

/* what `d` is declared in: a class, a namespace or a function (of a
   block's, the function it is in) */
static Optional<Declaration> declared_in(Declaration d)
{
    for (Optional<Scope> scope = d.scope(); scope; scope = scope->enclosing()) {
        if (auto owner = scope->owner())
            return owner;
        if (auto f = scope->function())
            return Declaration(*f);
    }
    return none_value;
}

/* the class template specialization around `f`, nearest first */
static Optional<Class> enclosing_specialization(Declaration f)
{
    for (auto owner = declared_in(f); owner; owner = declared_in(*owner))
        if (auto c = owner->as_class())
            if (instantiated_arguments(*c))
                return *c;
    return none_value;
}

static void append_member_qualifiers(DiagnosticText &out, FunctionQualifiers of)
{
    if (!of.of_object())
        return;
    if (of.cv.any()) {
        out.append(" ");
        out.append(cv_spelling(of.cv));
    }
    if (of.ref == RefQualifier::Lvalue)
        out.append(" &");
    if (of.ref == RefQualifier::Rvalue)
        out.append(" &&");
}

/* the scopes `d`, a function or a local entity's, is declared in, as the
   prefix of its qualified name: no inline namespace, classes with their
   arguments, a function "f(int)" */
static bool function_prefix(Context &context, const PrettyNames &names,
                            DiagnosticText &out, Declaration d)
{
    Optional<Declaration> owner = declared_in(d);
    if (!owner)
        return true;
    if (auto space = owner->as_namespace()) {
        if (!function_prefix(context, names, out, *owner))
            return false;
        if (space->is_inline())
            return true;
        if (owner->name() != Name(0))
            context.append_name(out, owner->name());
        else
            out.append("(anonymous namespace)");
        out.append("::");
        return true;
    }
    if (auto c = owner->as_class()) {
        if (!function_prefix(context, names, out, *owner))
            return false;
        names.append_class(out, *c);
        out.append("::");
        return true;
    }
    if (auto f = owner->as_function()) {
        if (!function_prefix(context, names, out, *f))
            return false;
        append_function_name(context, out, *f);
        out.append("(");
        if (!written_parameters_around(context, *f,
                                       enclosing_specialization(*f), out))
            return false;
        out.append(")::");
        return true;
    }
    return false;
}

/* "[T = int, N = 3" for the parameters of the specialization `s` of
   `function`'s or a class around it (a pack as "Ts = <int, double>") */
static void append_bindings(Context &context, const PrettyNames &names,
                            DiagnosticText &out, Specialization s,
                            Optional<Function> function, bool &any)
{
    Template of = s.of();
    uint32_t invented = 0;
    for (uint32_t i = 0; i < s.argument_count() && i < of.parameter_count();
         i++) {
        TemplateParameter parameter = of.parameter(i);
        uint32_t place = invented;
        if (parameter.invented)
            invented++;
        /* [impl.clang] clang leaves an unnamed template-parameter out */
        if (!parameter.invented && !parameter.name)
            continue;
        if (any)
            out.append(", ");
        else
            out.append(" [");
        any = true;
        if (!parameter.invented) {
            context.append_name(out, *parameter.name);
        } else if (!function ||
                   !invented_parameter_name(context, out, *function, place)) {
            out.append("auto:");
            out.append_integer(i + 1, false);
        }
        out.append(" = ");
        /* [impl.clang] a function template's may be overloaded by its
           parameters' types (a primary template only declared has no
           pattern) */
        auto pattern = of.pattern();
        names.append_argument(out, s, i,
                              s.typed_argument(i) ||
                                  (pattern && pattern->as_function()));
    }
}

/* the arguments of the specializations around `f` and its own, outermost
   first */
static void append_enclosing_bindings(Context &context,
                                      const PrettyNames &names,
                                      DiagnosticText &out, Declaration of)
{
    Optional<Function> f = of.as_function();
    OwnedArray<Declaration> chain;
    for (Optional<Declaration> d = of; d; d = declared_in(*d))
        chain.append(*d);
    bool any = false;
    for (size_t i = chain.size(); i-- > 0;) {
        Declaration d = chain[i];
        if (auto c = d.as_class()) {
            if (auto s = instantiated_arguments(*c))
                append_bindings(context, names, out, *s, f, any);
            continue;
        }
        auto function = d.as_function();
        if (!function || function->explicitly() == Explicitly::Specialized)
            continue;
        /* (what is declared in a function template's specialization has the
           enclosing classes' bindings, not the function's) */
        if (!f || !(*function == *f))
            continue;
        if (auto s = function->specialization())
            append_bindings(context, names, out, *s, *function, any);
    }
    if (any)
        out.append("]");
}

/* `declarator` with the denoted return type of `f`, its template's if one's
   ([impl.clang]: as written where it is dependent, a decltype-specifier
   aside); false for one not followed */
static bool append_returning(Context &context, DiagnosticText &out, Function f,
                             const WrittenSignature &written,
                             const DiagnosticText &declarator)
{
    Function pattern = f;
    Optional<Declaration> from = Declaration(f).instantiated_from();
    if (auto s = f.specialization())
        from = s->of().origin().pattern();
    if (from && from->as_function())
        pattern = *from->as_function();
    Type returned = pattern.declared_return_type();
    if (!returned.is_dependent()) {
        context.append_declaration(out, returned, declarator);
        return true;
    }
    if (returned.as_dependent_decltype()) {
        out.append("<dependent type>");
    } else {
        if (!written.trailing_followed)
            return false;
        out.append(written.result);
    }
    if (out.last() != '*' && out.last() != '&')
        out.append(" ");
    out.append(declarator);
    return true;
}

/* an inherited constructor's, which no declaration of the class writes */
static void append_parameter_types(Context &context, Function of,
                                   DiagnosticText &out)
{
    bool first = true;
    for (Parameter parameter : of.parameters()) {
        if (!first)
            out.append(", ");
        first = false;
        context.append_type(out, parameter.type);
    }
    if (!of.parameters().variadic())
        return;
    if (!first)
        out.append(", ");
    out.append("...");
}

/* the parameter of an implicit copy or move constructor, whose class clang
   names as in its own scope: "const S &" */
static void append_implicit_parameter(Context &context,
                                      const PrettyNames &names, Function of,
                                      DiagnosticText &out)
{
    for (Parameter parameter : of.parameters()) {
        ReferenceType reference = *parameter.type.as_reference();
        Type referred = reference.referred();
        if (referred.qualifiers().const_)
            out.append("const ");
        if (referred.qualifiers().volatile_)
            out.append("volatile ");
        Class c = *referred.as_class();
        if (c.is_closure())
            context.append_unnamed(out, c);
        else
            names.append_class(out, c);
        if (reference.is_lvalue())
            out.append(" &");
        else
            out.append(" &&");
    }
}

void keep_pretty_function_name(Context &context, Declaration in)
{
    for (Optional<Declaration> d = in; d; d = declared_in(*d))
        if (auto f = d->as_function())
            keep_written_signature(context, *f);
}

void keep_names_around(Context &context, Class local)
{
    if (context.source_location_uses.empty())
        return;
    if (auto around = declared_in(local))
        keep_pretty_function_name(context, *around);
}

/* declared in a templated class: a class template's member */
static bool in_templated_class(Function member)
{
    /* (the class's scope: a member template's own parameters are around
       it in an ordinary class too) */
    Optional<Scope> in = member.scope();
    while (in && in->kind() == ScopeKind::TemplateParameters)
        in = in->enclosing();
    return in && in->kind() == ScopeKind::Class && in->is_templated();
}

/* [impl.clang] a class template's member is spelled as its class declares
   it; any other function from the last declaration there was when it, a
   template's specialization, was made */
static void keep_declarator(Context &context, Function function,
                            SyntaxElement declaration, bool definition)
{
    if (!context.kept_declaration(function.where()))
        context.keep_declaration(function.where(),
                                 context.kept_syntax(declaration, true),
                                 definition);
    else if (!in_templated_class(function))
        context.keep_redeclaration(
            function, context.kept_syntax(declaration, true), definition);
}

void keep_function_declarator(Context &context, Function function,
                              SyntaxElement definition)
{
    /* (a friend a class template defines and a local class's member are
       not templated themselves; an imported unit's body may be analysed
       from any place) */
    if (!function.is_templated() && !context.scope().is_templated() &&
        context.module_units().current() == own_module_unit &&
        !FunctionDefinition(definition).function_body().defaulted())
        return;
    keep_declarator(context, function, definition, true);
}

void keep_template_declarator(Context &context, Function pattern,
                              SyntaxElement declaration)
{
    keep_declarator(context, pattern, declaration, false);
}

void keep_member_declarator(Context &context, Function member)
{
    if (!in_templated_class(member) && !member.is_templated())
        return;
    if (!context.declaring_member)
        keep_written_signature(context, member);
    else if (!context.kept_declaration(member.where()))
        context.keep_declaration(
            member.where(),
            context.kept_syntax(context.declaring_member, true));
}

bool append_pretty_function_name(Context &context, DiagnosticText &out,
                                 Declaration in, FunctionSpelling spelling)
{
    bool qualified = spelling == FunctionSpelling::MicrosoftQualified;
    PrettyNames names(context, qualified);
    Restore<Optional<const TypeNaming &>> naming(context.naming, names);
    if (auto c = in.as_class()) {
        /* (an implicit default constructor) */
        if (!function_prefix(context, names, out, in))
            return false;
        names.append_class(out, *c);
        out.append("::");
        context.append_name(out, in.name());
        out.append("()");
        append_enclosing_bindings(context, names, out, in);
        return true;
    }
    Function f = *in.as_function();
    if (qualified) {
        if (!function_prefix(context, names, out, f))
            return false;
        append_function_name(context, out, f);
        return !out.truncated();
    }
    bool signature = spelling == FunctionSpelling::MicrosoftSignature;
    Optional<Class> injected = enclosing_specialization(f);
    WrittenSignature written;
    if (f.inherited_from())
        append_parameter_types(context, f, written.parameters);
    else if (f.is_implicit() && f.is_constructor())
        append_implicit_parameter(context, names, f, written.parameters);
    else if (!written_signature(context, f, injected, written))
        return false;
    DiagnosticText declarator;
    if (signature)
        declarator.append("__cdecl ");
    if (!function_prefix(context, names, declarator, f))
        return false;
    /* (clang names a closure's constructor as an operator of its type) */
    Optional<Class> closure = f.member_of();
    if (closure && closure->is_closure() && f.is_constructor()) {
        out.append("auto ");
        context.append_unnamed(declarator, *closure);
    } else {
        append_function_name(context, declarator, f);
    }
    declarator.append("(");
    if (signature && written.parameters.empty())
        declarator.append("void");
    declarator.append(written.parameters);
    declarator.append(")");
    append_member_qualifiers(declarator, f.parameters().object_qualifiers());
    append_enclosing_bindings(context, names, declarator, f);
    if (f.is_static_member())
        out.append("static ");
    if (f.is_virtual())
        out.append("virtual ");
    if (f.is_constructor() || f.name().is_destructor()) {
        out.append(declarator);
    } else if (written.denoted) {
        if (!append_returning(context, out, f, written, declarator))
            return false;
    } else {
        out.append(written.result);
        if (written.result.last() != '*' && written.result.last() != '&')
            out.append(" ");
        out.append(declarator);
    }
    return !out.truncated();
}

} // namespace cplusplus::sema2

} // extern "C++"
