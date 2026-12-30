/*
 * destructor-call.cpp: [expr.prim.id.dtor] a destructor called by its name,
 * p->~T(), and of a scalar type a pseudo-destructor.  Ported from the old
 * analysis's sema/expression/destructor-call.cpp.
 */
module;

module cplusplus;

import :internal;
import :context;
import :rules_basic;
import :rules_class;
import :rules_declaration;
import :rules_initialization;
import :rules_template;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

/* a and b are the same type, cv-qualifiers aside ([expr.prim.id.dtor]/2) */
static bool same_unqualified(Type a, Type b)
{
    return a.unqualified() == b.unqualified();
}

/* the object `access` names, that `->` points to */
Analysed<ExpressionRules::DestroyedObject>
ExpressionRules::destroyed_object(Location at,
                                  PostfixOperationMemberAccess access)
{
    auto object = expression(access.object());
    if (!object)
        return object.failure();
    Expression glvalue = *object;
    if (access.op().is(PreprocessingOpOrPunc::Arrow)) {
        object = arrow_operand(context.location(access.op()), glvalue);
        if (!object)
            return object.failure();
        glvalue = *object;
        if (!glvalue.is_type_dependent()) {
            auto pointer = InitializationRules(context).pointer_value(glvalue);
            if (!pointer)
                return pointer.failure();
            auto to = pointer->type().as_pointer();
            if (!to)
                return not_a_class(context.location(access.op()),
                                   glvalue.type());
            glvalue = new (context)
                Indirection(glvalue.where(), *pointer, to->pointee());
        } else {
            glvalue = *dependent_operation(at, DependentForm::Indirection, 1,
                                           glvalue);
        }
    }
    return DestroyedObject{.operand = *object, .glvalue = glvalue};
}

/* the type `name` names in the class `c` of the destroyed object: the class
   by its own name, a member typedef or a member template's specialization (T
   of ~T<int>) */
Analysed<Optional<Type>> ExpressionRules::destroyed_by_class(Class c,
                                                             SyntaxElement name)
{
    Optional<Type> named;
    if (name.is_identifier()) {
        if (context.name(name) == Declaration(c).name())
            return Optional<Type>(Type::of_class(c));
        for (Declaration d : context.lookup_in(c.members(), context.name(name)))
            if (auto alias = d.as_type_alias())
                named = *alias;
        return named;
    }
    if (name.is_token() || !SimpleTemplateId::accepts(name.kind()))
        return named;
    SimpleTemplateId id(name);
    SyntaxElement written_name = id.template_id().name();
    Optional<Template> member;
    if (written_name.is_identifier())
        for (Declaration d :
             context.lookup_in(c.members(), context.name(written_name)))
            if (auto t = d.as_template())
                member = t;
    if (!member)
        return named;
    DeclarationRules declarations(context);
    auto type =
        TemplateArgumentRules(declarations).template_id_type(id, *member);
    if (!type)
        return type.failure();
    return Optional<Type>(*type);
}

/* [basic.lookup.classref]/3: the name of a specialization's template is its
   injected-class-name, found in the class wherever the call is; `in_class`:
   the object's class is known */
Analysed<Optional<Type>>
ExpressionRules::destroyed_by_template(Type destroyed, SyntaxElement name,
                                       bool in_class)
{
    Optional<Template> of;
    if (auto class_ = destroyed.as_class(); class_ && class_->specialization())
        of = class_->specialization()->of();
    else if (auto specialized = destroyed.dependent_specialization())
        of = specialized->of();
    SyntaxElement template_name = name;
    if (!name.is_token() && SimpleTemplateId::accepts(name.kind()))
        template_name = SimpleTemplateId(name).template_id().name();
    if (of && template_name.is_identifier() &&
        context.name(template_name) == of->name()) {
        auto visible = NameLookup(context).unqualified(
            context.name(template_name), template_name);
        if (!visible)
            return visible.failure();
        if (name.is_identifier() || visible->empty()) {
            return Optional<Type>(destroyed.unqualified());
        }
        if (!visible->first()->as_template() && in_class) {
            DeclarationRules declarations(context);
            auto type = TemplateArgumentRules(declarations)
                            .template_id_type(SimpleTemplateId(name), *of);
            if (!type)
                return type.failure();
            return Optional<Type>(*type);
        }
    }
    return Optional<Type>();
}

/* `~name`, or `name<...>::~name<...>` of the one name, that is declared
   nowhere here (none: another) */
Analysed<Optional<Type>>
ExpressionRules::destroyed_later(syntax::DestructorName name)
{
    syntax::UnqualifiedName written = syntax::unqualified_name(name.type);
    if (!written.name.is_identifier() ||
        (!name.type.is_token() && !written.template_id))
        return Optional<Type>();
    if (name.qualifier) {
        ScratchFrame<SyntaxElement> levels(context.scratch);
        (void)syntax::nested_name_components(name.qualifier, &levels);
        SyntaxElement first = syntax::unqualified_name(levels[0]).name;
        if (levels.size() != 1 || !written.template_id ||
            !first.is_identifier() ||
            !(context.name(first) == context.name(written.name)))
            return Optional<Type>();
    }
    auto visible = NameLookup(context).unqualified(context.name(written.name),
                                                   written.name);
    if (!visible)
        return visible.failure();
    if (!visible->empty())
        return Optional<Type>();
    DeclarationRules declarations(context);
    auto named = TemplateArgumentRules(declarations)
                     .written_member_name(Type::placeholder(), written);
    if (!named)
        return named.failure();
    return Optional<Type>(*named);
}

/* I::~I, of one identifier */
static bool names_twice(Context &context, syntax::DestructorName name)
{
    ScratchFrame<SyntaxElement> levels(context.scratch);
    (void)syntax::nested_name_components(name.qualifier, &levels);
    return levels.size() == 1 && levels.back().is_identifier() &&
           name.type.is_identifier() &&
           context.name(levels.back()) == context.name(name.type);
}

/* the type a qualified destructor's name names (none: `I::~I`, looked up as
   the unqualified name is) */
Analysed<Optional<Type>> ExpressionRules::destroyed_by_qualified(
    Location at, syntax::DestructorName name, Expression glvalue)
{
    /* (a pseudo-destructor's I::~I names the scalar type twice, of an
       object that is one or is still dependent) */
    ScratchFrame<SyntaxElement> levels(context.scratch);
    (void)syntax::nested_name_components(name.qualifier, &levels);
    SyntaxElement last = levels.back();
    bool twice = names_twice(context, name);
    bool scalar = glvalue.type().is_scalar();
    if (twice && (scalar || glvalue.is_type_dependent()))
        return Optional<Type>();
    if (scalar) {
        auto destroyed = scalar_qualified(at, name, glvalue.type());
        if (!destroyed)
            return destroyed.failure();
        return Optional<Type>(*destroyed);
    }
    /* [basic.lookup.classref]/4 */
    QualifyingScalar first;
    auto written_qualifier =
        qualifier(context, name.qualifier, false, first, glvalue.type());
    if (!written_qualifier)
        return written_qualifier.failure();
    /* [temp.dep]: what both names mean is known at instantiation,
       where the object's type says whether they named it */
    if (first.named) {
        auto destroyed = second_type_name(name, first);
        if (!destroyed)
            return destroyed.failure();
        return Optional<Type>(*destroyed);
    }
    if (written_qualifier->dependent) {
        Optional<Type> named = *written_qualifier->dependent;
        /* [basic.lookup.qual]/6: another name is a member of what the
           type's own is one of */
        auto member = named->as_dependent_name();
        if (member && last.is_identifier() && name.type.is_identifier() &&
            context.name(last) == member->name &&
            context.name(name.type) != member->name)
            named = context.dependent_name_type(member->qualifier,
                                                context.name(name.type));
        return named;
    }
    auto qualified = destroyed_qualified(*written_qualifier, last,
                                         first.searched, name.type);
    if (!qualified)
        return qualified.failure();
    return Optional<Type>(*qualified);
}

/* [class.dtor]/14, [basic.lookup.classref]/3: "If the unqualified-id is
   ~type-name, the type-name is looked up in the context of the entire
   postfix-expression.  If the type T of the object expression is of a class
   type C, the type-name is also looked up in the scope of class C" */
Analysed<Optional<Expression>>
ExpressionRules::destructor_call(PostfixOperationCall written,
                                 PostfixOperationMemberAccess access)
{
    syntax::DestructorName name = syntax::destructor_name(access.member());
    if (!name.type)
        return Optional<Expression>();
    Location at = context.location(SyntaxElement(written.node));
    if (SyntaxElement(written.arguments()))
        return context.ill_formed(written.arguments(), "class.dtor",
                                  "a destructor takes no arguments");
    auto object = destroyed_object(at, access);
    if (!object)
        return object.failure();
    Expression glvalue = object->glvalue;
    Optional<Type> named;
    Optional<Class> c = glvalue.type().as_class();
    if (c) {
        auto member = destroyed_by_class(*c, name.type);
        if (!member)
            return member.failure();
        named = *member;
    }
    if (!named && (!name.qualifier || (glvalue.is_type_dependent() &&
                                       names_twice(context, name)))) {
        /* (of a dependent `->`, the operand's pointee) */
        Type destroyed = glvalue.type();
        if (access.op().is(PreprocessingOpOrPunc::Arrow) &&
            glvalue.is_type_dependent())
            if (auto pointer = object->operand.type().as_pointer())
                destroyed = pointer->pointee();
        auto injected =
            destroyed_by_template(destroyed, name.type, c.has_value());
        if (!injected)
            return injected.failure();
        named = *injected;
    }
    /* [basic.lookup.classref]/3, /4: a name not found here may be found in the
       class of a dependent object, at instantiation */
    bool later = false;
    if (!named && glvalue.is_type_dependent()) {
        auto unfound = destroyed_later(name);
        if (!unfound)
            return unfound.failure();
        named = *unfound;
        later = named.has_value();
    }
    if (name.qualifier && !later) {
        auto qualified = destroyed_by_qualified(at, name, glvalue);
        if (!qualified)
            return qualified.failure();
        if (*qualified)
            named = *qualified;
    }
    if (!named) {
        auto type = DeclarationRules(context).simple_type_specifier(name.type);
        if (!type)
            return type.failure();
        named = *type;
    }
    auto made = destructor_values(at, glvalue, *named,
                                  static_cast<bool>(name.qualifier));
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* [class.dtor]/14, [class.mfct.non-static]/3: X::~X() in a member function,
   (*this).X::~X() */
Analysed<Expression>
ExpressionRules::own_destructor_call(PostfixOperationCall written,
                                     syntax::DestructorName name)
{
    Location at = context.location(SyntaxElement(written.node));
    QualifyingScalar first;
    auto class_ = qualifier(context, name.qualifier, false, first);
    if (!class_)
        return class_.failure();
    Optional<Type> named = class_->dependent;
    if (first.named)
        named = first.named;
    if (!named) {
        ScratchFrame<SyntaxElement> levels(context.scratch);
        (void)syntax::nested_name_components(name.qualifier, &levels);
        auto destroyed = destroyed_qualified(*class_, levels.back(),
                                             first.searched, name.type);
        if (!destroyed)
            return destroyed.failure();
        named = *destroyed;
    }
    Optional<Type> own = this_object();
    if (own && !own->is_dependent() && !named->is_dependent()) {
        Optional<Class> c = own->as_class();
        Optional<Class> of = named->as_class();
        if (!c || !of ||
            (!same_unqualified(*own, *named) && !c->derives_from(*of)))
            own = none_value;
    }
    if (!own)
        return context.ill_formed(at, "class.mfct.non-static",
                                  "call to non-static member function "
                                  "without an object argument");
    if (SyntaxElement(written.arguments()))
        return context.ill_formed(written.arguments(), "class.dtor",
                                  "a destructor takes no arguments");
    auto pointer = this_expression(at);
    if (!pointer)
        return pointer.failure();
    Expression object = new (context)
        Indirection(at, *pointer, pointer->type().as_pointer()->pointee());
    return destructor_values(at, object, *named, true);
}

/* [basic.lookup.qual]/6: "the second type-name is looked up in the same
   scope as the first": the type it names, of an object of the scalar type
   `object` */
Analysed<Type> ExpressionRules::scalar_qualified(Location at,
                                                 syntax::DestructorName name,
                                                 Type object)
{
    QualifyingScalar first;
    auto before = qualifier(context, name.qualifier, false, first);
    if (!before)
        return before.failure();
    if (before->dependent)
        return *before->dependent;
    if (before->region) {
        Optional<Declaration> owner = before->region->owner();
        if (owner)
            if (auto e = owner->as_enumeration())
                first.named = Type::of_enumeration(*e);
        if (owner && !first.named)
            return context.ill_formed(
                at, "expr.prim.id.dtor",
                "'{}' does not refer to a type name in pseudo-destructor "
                "expression; expected the name of type '{}'",
                *owner, object);
        if (!first.named)
            return context.ill_formed(at, "expr.prim.id.dtor",
                                      "expected a type name before '::~'");
    }
    if (!first.named->is_dependent() && !same_unqualified(object, *first.named))
        return context.ill_formed(
            at, "expr.prim.id.dtor",
            "the type of object expression ('{}') does not match the type "
            "being destroyed ('{}') in pseudo-destructor expression",
            object, *first.named);
    return second_type_name(name, first);
}

/* /6: `name`, after the `~`, looked up where `first` was */
Analysed<Type> ExpressionRules::second_type_name(syntax::DestructorName name,
                                                 const QualifyingScalar &first)
{
    bool template_id =
        !name.type.is_token() && SimpleTemplateId::accepts(name.type.kind());
    SyntaxElement id = name.type;
    if (template_id)
        id = SimpleTemplateId(name.type).template_id().name();
    if (first.searched && id.is_identifier()) {
        auto found = QualifiedNameRules(context).lookup(
            *first.searched, context.name(id), id, LookupFor::Any);
        if (!found)
            return found.failure();
        if (auto declared = found->first()) {
            DeclarationRules declarations(context);
            if (auto of = declared->as_template(); of && template_id)
                return TemplateArgumentRules(declarations)
                    .template_id_type(SimpleTemplateId(name.type), *of);
            if (auto alias = declared->as_type_alias(); alias && !template_id)
                return *alias;
            if (auto e = declared->as_enumeration(); e && !template_id)
                return Type::of_enumeration(*e);
        }
    }
    return DeclarationRules(context).simple_type_specifier(name.type);
}

static Optional<Class> class_of(Declaration named)
{
    if (auto alias = named.as_type_alias())
        return alias->as_class();
    return named.as_class();
}

static void found_elsewhere(Context &context, SyntaxElement name)
{
    context.extension_warning(
        context.location(name), "dtor-name",
        "ISO C++ requires the name after '::~' to be found in the same "
        "scope as the name before '::~'");
}

/* [impl.clang]: `name`, after I::~, which a qualifier looked up in the class
   of the object names the class `of` by, is an extension unless it is found
   where the expression is */
Checked ExpressionRules::destroyed_name_visible(SyntaxElement name, Class of)
{
    auto found = NameLookup(context, LookupFor::Type)
                     .unqualified(context.name(name), name);
    if (!found)
        return found.failure();
    auto first = found->first();
    if (!first || class_of(*first) != Optional<Class>(of))
        found_elsewhere(context, name);
    return done;
}

/* [basic.lookup.qual]/6: "in a qualified-id of the form
   nested-name-specifier_opt type-name :: ~ type-name the second type-name
   is looked up in the same scope as the first": the class the qualifier
   names, which the second name names too, or a base of it ([impl.clang]:
   its injected-class-name and, after a qualifier, a typedef-name found where
   the qualified-id is are extensions).  `last` is the qualifier's last name,
   looked up in `searched` */
Analysed<Type> ExpressionRules::destroyed_qualified(
    const Qualifier &qualifier, SyntaxElement last,
    Optional<QualifiedRegion> searched, SyntaxElement name)
{
    Optional<Class> of;
    Optional<Declaration> owner = qualifier.region->owner();
    if (owner)
        of = owner->as_class();
    if (owner && owner->as_namespace() && name.is_identifier())
        return context.ill_formed(name, "basic.lookup.qual",
                                  "no member named '~{}' in namespace '{}'",
                                  context.name(name), *owner);
    if (!of)
        return context.not_yet(name, "expr.prim.id.dtor",
                               "a qualified pseudo-destructor");
    Type destroyed = Type::of_class(*of);
    if (!name.is_identifier()) {
        auto type = DeclarationRules(context).simple_type_specifier(name);
        if (!type)
            return type.failure();
        if (type->unqualified() == destroyed)
            return destroyed;
    } else {
        Name written = context.name(name);
        SyntaxElement last_name = last;
        if (!last.is_token() && SimpleTemplateId::accepts(last.kind()))
            last_name = SimpleTemplateId(last).template_id().name();
        bool own = written == Declaration(*of).name();
        /* (N::E<int>::~E finds the template E in N, not the class) */
        if (own && last_name.is_identifier() &&
            context.name(last_name) == written &&
            (!searched || last.is_token())) {
            if (!searched)
                if (Checked found = destroyed_name_visible(name, *of); !found)
                    return found.failure();
            return destroyed;
        }
        Optional<Class> c;
        Optional<Declaration> lexical;
        if (searched) {
            auto found = QualifiedNameRules(context).lookup(
                *searched, written, name, LookupFor::Type);
            if (!found)
                return found.failure();
            if (auto first = found->first())
                c = class_of(*first);
        }
        if (!c) {
            auto found =
                NameLookup(context, LookupFor::Type).unqualified(written, name);
            if (!found)
                return found.failure();
            if (auto first = found->first())
                c = class_of(*first);
            if (searched && c)
                lexical = found->first();
        }
        if ((!c || lexical) && own) {
            found_elsewhere(context, name);
            return destroyed;
        }
        if (lexical) {
            context.extension_warning(
                context.location(name), "dtor-name",
                "qualified destructor name only found in lexical scope; omit "
                "the qualifier to find this type name by unqualified lookup");
            context.note(lexical->where(),
                         "type '{}' found by destructor name lookup",
                         Type::of_class(*c));
        }
        if (!c)
            return context.ill_formed(name, "class.dtor",
                                      "undeclared identifier '{}' in "
                                      "destructor name",
                                      written);
        if (*c == *of || of->derives_from(*c))
            return Type::of_class(*c);
        return context.ill_formed(name, "class.dtor",
                                  "no member named '~{}' in '{}'", written,
                                  destroyed);
    }
    return context.ill_formed(name, "class.dtor",
                              "destructor type does not match the type '{}' "
                              "of the nested-name-specifier",
                              destroyed);
}

/* [expr.prim.id.dtor]/2: "If the id-expression names a pseudo-destructor, T
   shall be a scalar type and the id-expression shall appear as the right
   operand of a class member access that forms the postfix-expression of a
   function call"; "the type of the object expression shall be ... the same
   as T, ignoring cv-qualification" */
Analysed<Expression> ExpressionRules::destructor_values(Location at,
                                                        Expression object,
                                                        Type named,
                                                        bool qualified)
{
    if (object.is_type_dependent() || named.is_dependent())
        return new (context) DestructorCall(at, object, named, !qualified);
    Type type = object.type();
    /* [class.temporary]/2 */
    if (object.is_prvalue())
        object = new (context) Materialize(object);
    auto c = type.as_class();
    if (!c) {
        /* ([ext:gnu_vector_size]: a vector's is one too) */
        if ((!type.is_scalar() && !type.as_vector()) ||
            !same_unqualified(type, named))
            return context.ill_formed(
                at, "expr.prim.id.dtor",
                "the type of object expression ('{}') does not match the "
                "type being destroyed ('{}') in pseudo-destructor "
                "expression",
                type, named);
        return new (context) DestructorCall(at, object, named, false);
    }
    if (Checked complete = TemplateRules(context).complete(type); !complete)
        return complete.failure();
    if (!type.is_complete())
        return context.ill_formed(at, "expr.ref",
                                  "member access into incomplete type '{}'",
                                  type.unqualified());
    auto of = named.as_class();
    if (!of)
        return context.ill_formed(at, "class.dtor",
                                  "destructor type '{}' in object destruction "
                                  "expression does not match the type '{}' of "
                                  "the object being destroyed",
                                  named, type);
    if (!same_unqualified(type, named)) {
        /* (a base's: of the base class subobject; [impl.clang]: in an
           instantiation without a qualifier too) */
        bool of_base = qualified || context.instantiation_depth > 0;
        if (!of_base || !c->derives_from(*of))
            return context.ill_formed(
                at, "class.dtor",
                "destructor type '{}' in object destruction expression does "
                "not match the type '{}' of the object being destroyed",
                named, type);
        object = new (context) BaseSubobject(object, *of);
    }
    auto destructor = of->destructor();
    if (destructor && destructor->is_deleted()) {
        Failed failed = context.ill_formed(at, "dcl.fct.def.delete",
                                           "attempt to use a deleted function");
        context.note(destructor->where(),
                     "'{}' has been explicitly marked deleted here",
                     Declaration(*destructor));
        return failed;
    }
    if (destructor)
        if (Checked checked =
                AccessRules(context).accessible(at, *destructor, *of);
            !checked)
            return checked.failure();
    /* [temp.inst]: a destructor written and not defined here destroys the
       subobjects where it is, so their destructors are not needed here (one
       defined later marks the class then) */
    if (!context.within.unevaluated && !of->is_pattern() &&
        !of->is_destroyed_elsewhere())
        context.mark_constructed(*of, at, ObjectUse::Destroyed);
    return new (context)
        DestructorCall(at, object, Type::of_class(*of),
                       !qualified && dispatches_destructor(*of));
}

} // namespace cplusplus::sema

} // extern "C++"
