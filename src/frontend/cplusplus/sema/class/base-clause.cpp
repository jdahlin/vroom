/*
 * base-clause.cpp: [class.derived] Derived classes: the base-clause of a
 * class-head ([class.pre]).
 *
 *     base-clause:
 *         : base-specifier-list
 *
 *     base-specifier-list:
 *         base-specifier ..._opt
 *         base-specifier-list , base-specifier ..._opt
 *
 * [class.derived]/2: "The class-or-decltype shall denote a (possibly
 * cv-qualified) class type that is not an incompletely defined class";
 * /1: "Unless redeclared in the derived class, members of a base class are
 * also considered to be members of the derived class."  A base the parser
 * knows (a class it has read the member-specification of) is searched
 * after the derived class's own region; of another base nothing is known,
 * and a name not found in the class is unknown, as before.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"

namespace cplusplus
{

/*
 * [class.derived]/2: the class a base-specifier's class-or-decltype
 * denotes (base) and the token to report it at (id): a type-name, one
 * after a nested-name-specifier, or a simple-template-id naming a class
 * template's specialization ([temp.names]/1; decltype has no rules yet)
 */
AnalysisResult SemanticAnalysis::base_class_name(SyntaxElement name,
                                                 SyntaxRef n,
                                                 Optional<sema::Declared> &base,
                                                 TokenIndex &id)
{
    if (name.is(SyntaxKind::SimpleTemplateId)) {
        TypeIndex t = 0;
        VTRY(r, template_type(name, {}, false, t));
        id = name.first_token();
        if (type_table[t].kind != Type::Kind::ClassType)
            return not_supported_because(
                n, "class.derived",
                "a base simple-template-id that does not name a class type");
        base = declared_or_none(type_table[t].entity);
        return AnalysisResult::WellFormed;
    }
    if (name.is(SyntaxKind::ClassOrDecltype) &&
        ((name.size() == 2 &&
          first_element(name.elements()).is(SyntaxKind::NestedNameSpecifier) &&
          first_element(name.elements(1)).is(SyntaxKind::SimpleTemplateId)) ||
         (name.size() == 3 &&
          first_element(name.elements()).is(SyntaxKind::NestedNameSpecifier) &&
          first_element(name.elements(1)).is(StandardKeyword::Template) &&
          first_element(name.elements(2)).is(SyntaxKind::SimpleTemplateId)))) {
        const Analysed<QualifiedType> named = qualified_type_name(name);
        if (named.result() != AnalysisResult::WellFormed)
            return named.result();
        TypeIndex t = named.value().unqualified();
        id = last_element(name.elements()).first_token();
        if (type_table[t].kind != Type::Kind::ClassType)
            return not_supported_because(
                n, "class.derived",
                "a qualified base template-id that does not name a class type");
        base = declared_or_none(type_table[t].entity);
        return AnalysisResult::WellFormed;
    }
    /* [class.derived]: class-or-decltype's decltype-specifier */
    if (name.is(SyntaxKind::DecltypeSpecifier)) {
        QualifiedType t;
        VTRY(r, decltype_type(name, t));
        id = name.first_token();
        if (type_table[t.unqualified()].kind != Type::Kind::ClassType &&
            type_table[t.unqualified()].kind != Type::Kind::Dependent &&
            !depends_on_template_parameter(t))
            return ill_formed(n,
                              "a base-specifier shall name a class: the "
                              "decltype-specifier does not denote a class "
                              "type",
                              "class.derived");
        if (type_table[t.unqualified()].kind != Type::Kind::ClassType)
            return not_supported_because(
                n, "class.derived",
                "a base decltype-specifier that does not denote a class type");
        base = declared_or_none(type_table[t.unqualified()].entity);
        /* [impl.clang] a closure type's base (or another unnamed
           class's): its layout is not reported as clang names it yet */
        if (!entity_table[base].name)
            return not_supported_because(n, "class.derived",
                                         "a base that is an unnamed class");
        return AnalysisResult::WellFormed;
    }
    if (!name.is_token() && !name.is(SyntaxKind::ClassOrDecltype))
        return not_supported_because(
            n, "class.derived",
            "a base specified by a node that is no class-or-decltype");
    size_t before = unsupported.size();
    AnalysisResult named = named_class(name, n, base, id);
    if (named == AnalysisResult::IllFormed)
        return named;
    if (named != AnalysisResult::WellFormed) {
        /* a class whose definition was not analysed, a name not found */
        unsupported.resize(before);
        /* a base a refused declaration held: that declaration's reason */
        if (name.is_token() &&
            tokens[name.token()].kind == TokenKind::Identifier) {
            LookupResult found = lookup_unqualified(
                tokens.identifier(name.token()), LookupFilter::Types);
            if (found.unknown) {
                AnalysisResult held = not_supported(
                    n, unknown_name_subclause(found, "class.derived"));
                name_lookup_detail(name.token(), found);
                return held;
            }
        }
        return not_supported_because(
            n, "class.derived",
            "a base name for which no analysed class was found");
    }
    return AnalysisResult::WellFormed;
}

/*
 * The base-clause of the class c being defined, defined with class-key
 * key.  [class.derived]/2: "A class-or-decltype shall denote a (possibly
 * cv-qualified) class type that is not an incompletely defined class
 * ([class.mem]); any cv-qualifiers are ignored.  The class denoted by the
 * class-or-decltype of a base-specifier is called a direct base class for
 * the class being defined."  [class.mi]/3: "A class shall not be specified
 * as a direct base class of a derived class more than once."
 * [class.access.base]/2: "In the absence of an access-specifier for a base
 * class, public is assumed when the derived class is defined with the
 * class-key struct and private is assumed when the class is defined with
 * the class-key class."
 *
 * Each base class subobject gets its offset with the class's layout, at
 * the closing } ([abi:class-types], abi/itanium/layout.cpp); one that is
 * not empty is also a field of the class.  [class.mi]/4: "A base class
 * specifier that contains the keyword virtual specifies a virtual base
 * class.  For each distinct base class that is specified virtual, the
 * most derived object shall contain a single base class subobject of that
 * type": a virtual base is no field, and the class's virtual bases, direct
 * and indirect, are listed with it (entity::first_virtual_base) in the
 * order of their construction ([class.base.init]/13.1), each a subobject
 * entity whose offset the layout gives (abi/itanium/layout.cpp).
 */
AnalysisResult SemanticAnalysis::base_clause(sema::Class c, BaseClause n,
                                             StandardKeyword key)
{
    /* [temp.spec]/6: a base-clause is checked */
    FlagSet checked(explicit_declaration_names, false);
    /* [temp.variadic]/5.3: "In a base-specifier-list; the pattern is a
       base-specifier": a base-specifier followed by an ellipsis is one
       base per element of the packs it names (an instantiation's; in a
       template's own definition they are not known) */
    OwnedArray<SyntaxElement> listed;
    OwnedArray<bool> expanded;
    for (auto item : n.elements(1)) {
        if (!item.is(SyntaxKind::BaseSpecifierList)) {
            listed.append(item);
            expanded.append(false);
            continue;
        }
        for (SyntaxElement one : item.elements()) {
            if (one.is(PreprocessingOpOrPunc::Comma))
                continue;
            if (one.is(PreprocessingOpOrPunc::Ellipsis)) {
                if (expanded.empty())
                    return not_supported_because(
                        n, "temp.variadic",
                        "an ellipsis with no preceding base-specifier");
                expanded[expanded.size() - 1] = true;
                continue;
            }
            listed.append(one);
            expanded.append(false);
        }
    }
    OwnedArray<SyntaxElement> specifiers;
    /* each specifier's pack element, UINT32_MAX for none */
    OwnedArray<uint32_t> elements;
    /* the base class of a specifier that expands __builtin_dedup_pack,
       else none */
    OwnedArray<QualifiedType> deduplicated;
    for (size_t i = 0; i < listed.size(); i++) {
        if (!expanded[i]) {
            specifiers.append(listed[i]);
            elements.append(UINT32_MAX);
            deduplicated.append(QualifiedType());
            continue;
        }
        /* [ext:clang_builtin_templates] one base per type */
        if (SyntaxElement dedup = dedup_pack_pattern(listed[i])) {
            OwnedArray<QualifiedType> types;
            bool dependent = false;
            VTRY(r, dedup_pack_types(dedup, types, dependent));
            if (dependent)
                return not_supported_because(n, "temp.variadic",
                                             "a base-specifier pack expansion "
                                             "whose length is not known");
            for (QualifiedType t : types) {
                if (type_table[t.unqualified()].kind != Type::Kind::ClassType)
                    return not_supported_because(
                        n, "class.derived",
                        "a base of __builtin_dedup_pack that is no class");
                specifiers.append(listed[i]);
                elements.append(UINT32_MAX);
                deduplicated.append(t);
            }
            continue;
        }
        TokenIndex first = listed[i].token(), end = first + 1;
        if (!listed[i].is_token()) {
            first = listed[i].first_token();
            end = listed[i].end_token();
        }
        uint32_t count = 0;
        if (!expansion_count(first, end, count))
            return not_supported_because(
                n, "temp.variadic",
                "a base-specifier pack expansion whose length is not known");
        for (uint32_t e = 0; e < count; e++) {
            specifiers.append(listed[i]);
            elements.append(e);
            deduplicated.append(QualifiedType());
        }
    }
    /* [class.derived]/2: "A class-or-decltype shall denote a (possibly
       cv-qualified) class type that is not an incompletely defined class
       ... During the lookup for a base class name, non-type names are
       ignored" (base_class_name).  All named first: a specialization
       instantiated here lists its own bases in class_bases, which must
       come before this class's range */
    OwnedArray<Optional<sema::Declared>> named_bases;
    OwnedArray<TokenIndex> named_ids;
    for (size_t si = 0; si < specifiers.size(); si++) {
        SyntaxElement name = specifiers[si];
        if (name.is(SyntaxKind::BaseSpecifier))
            name = last_element(name.elements());
        TokenIndex id = 0;
        Optional<sema::Declared> base;
        AnalysisResult named = AnalysisResult::WellFormed;
        size_t unsupported_before = unsupported.size();
        if (deduplicated[si].bits) {
            base = declared_or_none(
                type_table[deduplicated[si].unqualified()].entity);
            id = name.first_token();
        } else {
            ExpansionScope scope(*this, elements[si] != UINT32_MAX,
                                 elements[si]);
            named = base_class_name(name, n, base, id);
        }
        /* [impl.clang] a base whose error is reported (an ill-formed
           specialization's instantiation) is left out and the class is
           defined without it */
        if (named == AnalysisResult::IllFormed && !instantiation_depth &&
            unsupported.size() == unsupported_before) {
            record_recovered_error();
            named_bases.append({});
            named_ids.append(id);
            continue;
        }
        if (named != AnalysisResult::WellFormed)
            return named;
        /* [class.derived]/2: complete each base before recording this class's
           first_base, since completing a base specialization appends its own
           entries to class_bases */
        /* ([temp.inst]/2: also a specialization whose instantiation was
           deferred to the end of the class it was named in) */
        complete_for_trait(base->to_class());
        /* (a member class declared with its specialization, deferred while
           an argument of that is being defined: a base requires it here,
           V8's struct SavedData : TemporaryRegisterScopeBase<Self>::SavedData)
         */
        if (base && !entity_table[base].details().size)
            define_deferred_member_class(base->to_class(), true);
        named_bases.append(base);
        named_ids.append(id);
    }
    entity_table.set(entity_table[c], &EntityDetails::first_base,
                     class_bases.size());
    entity_table.set(entity_table[c], &EntityDetails::base_count, 0);
    for (size_t si = 0; si < specifiers.size(); si++) {
        SyntaxElement specifier = specifiers[si];
        Access access = Access::Public;
        bool is_virtual = false;
        if (key == StandardKeyword::Class)
            access = Access::Private;
        SyntaxElement name = specifier;
        if (specifier.is(SyntaxKind::BaseSpecifier)) {
            auto b = specifier;
            name = last_element(b.elements());
            uint32_t before = b.size() - 1;
            for (SyntaxElement word : b.elements()) {
                if (!before)
                    break;
                before--;
                if (!word.is_token())
                    /* an attribute-specifier-seq */
                    return not_supported_because(
                        specifier, "class.derived",
                        "a base-specifier with a part before the name that is "
                        "no keyword (such as an attribute)");
                switch (word.keyword()) {
                case StandardKeyword::Public:
                    access = Access::Public;
                    break;
                case StandardKeyword::Protected:
                    access = Access::Protected;
                    break;
                case StandardKeyword::Private:
                    access = Access::Private;
                    break;
                case StandardKeyword::Virtual:
                    is_virtual = true;
                    break;
                default:
                    return not_supported_because(
                        specifier, "class.derived",
                        "a base-specifier with a keyword other than an access "
                        "specifier or virtual");
                }
            }
        }
        TokenIndex id = named_ids[si];
        Optional<sema::Declared> left_out = named_bases[si];
        /* (one left out above) */
        if (!left_out)
            continue;
        const sema::Declared base = left_out.value();
        const Entity &bx = entity_table[base];
        /* (a class whose definition the analysis could not follow: not
           known to be incomplete) */
        if (!entity_table[base].details().size &&
            bx.kind != Entity::Kind::ClassType)
            return not_supported_because(
                specifier, "class.derived",
                "a base that names no class type and has no size");
        if (!entity_table[base].details().size)
            return ill_formed_at_token(id,
                                       "the class-or-decltype shall denote a "
                                       "class type that is not an "
                                       "incompletely defined class",
                                       "class.derived");
        if (bx.final_)
            return ill_formed_at_token(id,
                                       "a class marked final shall not be "
                                       "specified as a direct base class",
                                       "class.derived");
        for (sema::Base base_index : c.bases())
            if (base_index.type().unqualified() == bx.type.unqualified())
                return ill_formed_at_token(id,
                                           "a class shall not be specified as "
                                           "a direct base class of a derived "
                                           "class more than once",
                                           "class.mi");
        const sema::VariableDeclaration e = new_variable(0, c);
        e.declare_type(base.type());
        e.declare_nonstatic_member();
        entity_table[e].base_subobject = true;
        entity_table[e].dependent_base = dependent_base_specifier(c, name);
        e.define();
        e.declare_access(access);
        entity_table[e].virtual_base = is_virtual;
        entity_table.add_declaration(e, current_declaration);
        if (is_virtual) {
            /* [class.mi]/4: no member of the class; its offset is in the
               complete object's layout */
            e.declare_field_number(UINT32_MAX);
        } else if (empty_class(class_of(base))) {
            /* [class.derived]/4 (Note): "A base class subobject may be of
               zero size": an empty class's ([abi:definitions]; a dynamic class
               has its virtual table pointer) */
            e.declare_field_number(UINT32_MAX);
        } else {
            e.declare_field_number(entity_table[c].member_count);
            /* (a class analysed since added its members after c's) */
            make_members_contiguous(c);
            class_members.append(field_of(e));
            entity_table[c].member_count++;
        }
        class_bases.append(sema::Base{sema::indexed, e});
        entity_table.edit(entity_table[c]).base_count++;
    }
    /* [class.base.init]/13.1: the virtual base classes "in the order they
       appear on a depth-first left-to-right traversal of the directed
       acyclic graph of base classes": each base's own virtual bases, then
       the base if it is virtual, each class once */
    OwnedArray<sema::Class> order;
    for (sema::Base b : c.bases()) {
        const sema::Class of = b.cls();
        Optional<sema::Class> bx = of.if_declared();
        if (!bx)
            continue;
        for (sema::Base v : bx->virtual_bases()) {
            sema::Class vc = base_class_of(v);
            bool seen = false;
            for (sema::Class o : order)
                seen = seen || o == vc;
            if (!seen) {
                order.append(vc);
            }
        }
        if (!b.is_virtual())
            continue;
        bool seen = false;
        for (sema::Class o : order)
            seen = seen || o == of;
        if (!seen)
            order.append(of);
    }
    auto first = class_virtual_bases.size();
    for (sema::Class virtual_class : order) {
        bool direct = false;
        for (sema::Base b : c.bases())
            if (b.is_virtual() && b.cls() == virtual_class) {
                direct = true;
                class_virtual_bases.append(b);
            }
        if (!direct) {
            /* an indirect virtual base: a subobject entity of its own */
            sema::VariableDeclaration v = new_variable(0, c);
            entity_table[v].type = entity_table[virtual_class].type;
            entity_table[v].nonstatic_member = true;
            entity_table[v].base_subobject = true;
            entity_table[v].virtual_base = true;
            entity_table[v].defined = true;
            entity_table[v].field = UINT32_MAX;
            class_virtual_bases.append(sema::Base{sema::indexed, v});
        }
    }
    entity_table.set(entity_table[c], &EntityDetails::first_virtual_base,
                     first);
    entity_table.set(entity_table[c], &EntityDetails::virtual_base_count,
                     order.size());
    return AnalysisResult::WellFormed;
}

Optional<sema::Field> SemanticAnalysis::virtual_base_of(sema::Class c,
                                                        sema::Class v) const
{
    for (sema::Base b : c.virtual_bases())
        if (base_class_of(b) == v.index())
            return field_of(b);
    return {};
}

/* [abi:class-types] III "in inheritance graph order": each direct base in
   declaration order, a virtual one before its own virtual bases */
void SemanticAnalysis::virtual_bases_in_graph_order(
    sema::Class c, OwnedArray<sema::Class> &out) const
{
    for (sema::Base b : c.bases()) {
        Optional<sema::Class> of = base_class_of(b).if_declared();
        if (!of)
            continue;
        if (entity_table[b].virtual_base) {
            bool seen = false;
            for (sema::Class o : out)
                seen = seen || o == of.value();
            if (!seen)
                out.append(of.value());
        }
        if (of->has_virtual_bases())
            virtual_bases_in_graph_order(of.value(), out);
    }
}

uint32_t SemanticAnalysis::nonvirtual_subobjects(sema::Class c,
                                                 sema::Class base) const
{
    uint32_t count = 0;
    for (sema::Base b : c.bases()) {
        if (entity_table[b].virtual_base)
            continue;
        Optional<sema::Class> of = base_class_of(b).if_declared();
        if (!of)
            continue;
        if (of.value() == base)
            count++;
        count += nonvirtual_subobjects(of.value(), base);
    }
    return count;
}

uint32_t SemanticAnalysis::base_subobjects(sema::Class c,
                                           sema::Class base) const
{
    uint32_t count = nonvirtual_subobjects(c, base);
    for (sema::Class v : c.virtual_base_classes()) {
        if (v == base)
            count++;
        count += nonvirtual_subobjects(v, base);
    }
    return count;
}

uint32_t
SemanticAnalysis::base_subobjects(sema::Class c,
                                  Optional<sema::Declared> base_declared) const
{
    Optional<sema::Class> derived = c.if_declared(), of;
    if (base_declared)
        of = as_class(index_of(base_declared));
    if (!derived || !of)
        return 0;
    return base_subobjects(derived.value(), of.value());
}

/*
 * [temp.dep]/3: "In the definition of a class or class template, the scope
 * of a dependent base class is not examined during unqualified name lookup
 * either at the point of definition of the class template or member or
 * during an instantiation of the class template or member."  Analysis
 * looks up names in a specialization's class, made from the template's
 * class-specifier; the specialization's base subobjects whose
 * base-specifier depends on a template-parameter are marked
 * (entity::dependent_base).  Class c's scope is passed over when the name
 * is found in such a base and in nothing else of c's; unknown when a
 * dependent base and c itself or another base may both have it.
 */
bool SemanticAnalysis::dependent_base_specifier(sema::Class c,
                                                SyntaxElement name) const
{
    if (!c.instantiated())
        return member_class_dependent_base(c, name);
    TokenIndex first = name.token(), end = name.token() + 1;
    if (!name.is_token()) {
        first = name.first_token();
        end = name.end_token();
    }
    for (TokenIndex t = first; t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        /* (a name after :: is a member's, not the parameter's) */
        if (t > first &&
            tokens[t - 1].kind == TokenKind::OperatorOrPunctuator &&
            preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc) ==
                PreprocessingOpOrPunc::ColonColon)
            continue;
        /* the class's own names before its members: the
           injected-class-name and the template-parameters' */
        Optional<sema::Declared> e = find_declared(c, tokens.identifier(t));
        if (e && e != c)
            return true;
    }
    return false;
}

bool SemanticAnalysis::in_dependent_base_only(sema::Class c, uint32_t name,
                                              bool &unknown) const
{
    unknown = false;
    bool dependent = false;
    for (sema::Base base_index : c.bases())
        if (base_index.dependent())
            dependent = true;
    if (!dependent || entity_table.find(c, name))
        return false;
    bool in_dependent = false, in_other = false;
    for (sema::Base base : c.bases()) {
        const sema::Class of = base.cls();
        bool ambiguous = false;
        Optional<sema::Declared> e = class_member_lookup(of, name, ambiguous);
        if (!e && !ambiguous)
            continue;
        if (base.dependent())
            in_dependent = true;
        else
            in_other = true;
    }
    if (in_dependent && in_other) {
        unknown = true;
        return false;
    }
    return in_dependent;
}

/*
 * [temp.dep.type]/1, /7: in a member class c of a class template (here a
 * member of its specialization), a base-specifier whose first name is a
 * class member of an enclosing class up to that specialization (a member
 * of the current instantiation of the template, not c's), or that
 * specialization's injected-class-name, names a dependent type that is
 * not c's current instantiation: a dependent base ([temp.dep]/3)
 */
bool SemanticAnalysis::member_class_dependent_base(sema::Class c,
                                                   SyntaxElement name) const
{
    TokenIndex first = name.token();
    if (!name.is_token())
        first = name.first_token();
    if (tokens[first].kind != TokenKind::Identifier)
        return false;
    uint32_t id = tokens.identifier(first);
    bool templated = false;
    for (sema::Scope k = c.enclosing(); k.class_scope(); k = k.parent())
        if (entity_table[k].instantiation)
            templated = true;
    if (!templated)
        return false;
    for (sema::Scope k = c.enclosing(); k.class_scope(); k = k.parent()) {
        Optional<sema::Declared> e = declared_or_none(entity_table.find(k, id));
        if (e && (index_of(e) == k ||
                  (entity_table[e].kind == Entity::Kind::ClassType &&
                   entity_table[e].enclosing == k)))
            return true;
        if (e || entity_table[k].instantiation)
            return false;
    }
    return false;
}

/*
 * [class.derived]/2: "A class B is a base class of a class D if it is a
 * direct base class of D or a direct base class of one of D's base
 * classes."  The direct base subobject of c through which base is
 * reached; ambiguous ([class.member.lookup]/6, [conv.ptr]/3) when two of
 * them lead to it.
 */
Optional<sema::Field> SemanticAnalysis::base_step(Optional<sema::Class> c,
                                                  sema::Class base,
                                                  bool &ambiguous) const
{
    Optional<sema::Class> derived = c, to = base.if_declared();
    if (!derived || !to)
        return {};
    Optional<sema::Field> found;
    for (sema::Base b : derived->bases()) {
        Optional<sema::Class> of = base_class_of(b).if_declared();
        if (of && (of.value() == to.value() ||
                   base_subobjects(of.value(), to.value()))) {
            found = field_of(b);
            break;
        }
    }
    if (found && base_subobjects(derived.value(), to.value()) > 1)
        ambiguous = true;
    return found;
}

/*
 * [class.member.lookup]/1-/6: "The lookup set for N in C ... If C contains
 * a declaration of the name N, ... the result is S(N,C).  Otherwise ...
 * S(N,C) is calculated as follows: ... merge each such lookup set S(N,Bi)
 * in turn into S(N,C)"; /6: "if the declaration sets differ, the merge is
 * ambiguous".  A name declared in two bases is ambiguous here even when
 * it is the same static member ([class.member.lookup]/6.2 allows that).
 */
/*
 * [temp.local]: whether e, which class scope c binds name to, is a
 * template-parameter's name bound to its argument (instantiate_class's), not
 * a member of c: no member lookup finds it.  [temp.local]/6 lets no member of
 * the template's definition have a parameter's name; an explicit
 * specialization's may, and is its own member.
 */
bool SemanticAnalysis::names_template_argument(sema::Class c, uint32_t name,
                                               sema::Declared e) const
{
    if (!c.instantiated())
        return false;
    if (!entity_table[e].argument_bound && e.enclosing() == c)
        return false;
    const InstantiationRecord &record =
        instantiations[entity_table[c].instantiation];
    TemplateRef of = entity_table[record.template_entity].template_record;
    if (record.pattern)
        of = TemplateRef::from_number(record.pattern);
    const FunctionTemplate &t = function_templates[of];
    for (Optional<sema::Declared> parameter : template_parameters_of(t))
        if (entity_table[parameter].name == name)
            return true;
    return false;
}

Optional<sema::Declared> SemanticAnalysis::class_member_lookup(
    sema::Class c, uint32_t name, bool &ambiguous, LookupFilter filter) const
{
    return class_member_found(c, name, ambiguous, filter).declared;
}

/* [class.member.lookup]: the declaration and the scope whose binding of the
   name it is (c's own, or the one a base's lookup found it bound in) */
SemanticAnalysis::MemberFound
SemanticAnalysis::class_member_found(sema::Class c, uint32_t name,
                                     bool &ambiguous, LookupFilter filter) const
{
    require_complete(c);
    if (Optional<sema::Declared> e = c.scope().find(name, filter))
        if (!names_template_argument(c, name, e.value()))
            return {.declared = e, .bound_in = c.scope()};
    return base_member_found(c, name, ambiguous, filter);
}

Optional<sema::Declared>
SemanticAnalysis::base_member_lookup(sema::Class c, uint32_t name,
                                     bool &ambiguous, LookupFilter filter) const
{
    return base_member_found(c, name, ambiguous, filter).declared;
}

SemanticAnalysis::MemberFound
SemanticAnalysis::base_member_found(sema::Class c, uint32_t name,
                                    bool &ambiguous, LookupFilter filter) const
{
    bool merged_ambiguous = false;
    MemberFound found = base_member_merge(c, name, merged_ambiguous, filter);
    /* the merge compares the bases' results only: a declaration found
       through one base may hide what another base's lookup found
       ambiguous ([class.member.lookup]/6.1, Example 1's S(x,F)) */
    if (merged_ambiguous) {
        bool proven = false;
        if (filter == LookupFilter::Any)
            if (Optional<sema::Declared> one = dominant_member(c, name, proven))
                return {.declared = one, .bound_in = {}};
        ambiguous = true;
    }
    return found;
}

/*
 * [class.member.lookup]/5-/6: the lookup set of name in c as the
 * declarations of the base class subobjects whose class declares the name
 * and that no other such subobject has as a base class subobject (/6.1: "if
 * each of the subobject members of S(N,Bi) is a base class subobject of at
 * least one of the subobject members of S(N,C) ... S(N,C) is unchanged").
 * Each non-virtual base is a subobject of its own, each virtual base one
 * subobject of c ([class.mi]/4, /6).  The merge in base order of /6 keeps
 * exactly the subobjects no other one dominates.
 */
/*
 * [class.mi]/4, /6: the base class subobjects of c as a graph, node 0 c
 * itself, each node with its direct bases' nodes (edges[first_base ..
 * first_base + base_count)): a node per non-virtual base, one per virtual
 * base class however many classes have it
 */
void SemanticAnalysis::subobject_graph(sema::Class c,
                                       OwnedArray<SubobjectNode> &nodes,
                                       OwnedArray<uint32_t> &edges) const
{
    OwnedArray<sema::Class> virtual_classes;
    OwnedArray<uint32_t> virtual_nodes, work;
    nodes.clear();
    edges.clear();
    nodes.append(SubobjectNode{
        .of = c, .first_base = 0, .base_count = 0, .virtual_base = false});
    work.append(0);
    while (!work.empty()) {
        uint32_t i = work.back();
        work.resize(work.size() - 1);
        const sema::Class walked_class = nodes[i].of;
        require_complete(walked_class);
        uint32_t count = entity_table[walked_class].details().base_count;
        auto first = edges.size();
        edges.extend(count);
        nodes[i].first_base = first;
        nodes[i].base_count = count;
        uint32_t k = 0;
        for (sema::Base b : walked_class.bases()) {
            sema::Class base_of = b.cls();
            uint32_t node = UINT32_MAX;
            if (b.is_virtual())
                for (size_t v = 0; v < virtual_classes.size(); v++)
                    if (virtual_classes[v] == base_of)
                        node = virtual_nodes[v];
            if (node == UINT32_MAX) {
                node = nodes.size();
                nodes.append(SubobjectNode{.of = base_of,
                                           .first_base = 0,
                                           .base_count = 0,
                                           .virtual_base = b.is_virtual()});
                work.append(node);
                if (b.is_virtual()) {
                    virtual_classes.append(base_of);
                    virtual_nodes.append(node);
                }
            }
            edges[first + k++] = node;
        }
    }
}

/* whether node to is a base class subobject of node from (or it) */
bool SemanticAnalysis::subobject_reaches(const OwnedArray<SubobjectNode> &nodes,
                                         const OwnedArray<uint32_t> &edges,
                                         uint32_t from, uint32_t to) const
{
    OwnedArray<uint8_t> seen;
    OwnedArray<uint32_t> work;
    seen.resize(nodes.size());
    for (unsigned char &k : seen)
        k = 0;
    work.append(from);
    while (!work.empty()) {
        uint32_t i = work.back();
        work.resize(work.size() - 1);
        if (i == to)
            return true;
        if (seen[i])
            continue;
        seen[i] = 1;
        for (uint32_t k = 0; k < nodes[i].base_count; k++)
            work.append(edges[nodes[i].first_base + k]);
    }
    return false;
}

Optional<sema::Declared>
SemanticAnalysis::dominant_member(sema::Class c, uint32_t name, bool &proven,
                                  LookupFilter filter) const
{
    OwnedArray<SubobjectNode> nodes;
    OwnedArray<uint32_t> edges;
    subobject_graph(c, nodes, edges);
    /* the declaration of name each subobject's class has (c's own left
       out: base_member_lookup's is of the bases) */
    OwnedArray<Optional<sema::Declared>> declares;
    declares.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); i++) {
        const sema::Class of = nodes[i].of;
        declares[i] = {};
        if (!i)
            continue;
        if (Optional<sema::Declared> e =
                declared_or_none(entity_table.find(of, name))) {
            /* (a lookup that ignores non-type names: the class or
               enumeration a member of the name hides, [basic.lookup.elab]) */
            Entity::Kind k = entity_table[e].kind;
            bool non_type =
                k != Entity::Kind::ClassType &&
                k != Entity::Kind::Enumeration &&
                k != Entity::Kind::TypedefName &&
                (k != Entity::Kind::None || entity_table[e].held_by_template);
            if (filter == LookupFilter::Types && non_type)
                e = declared_or_none(entity_table[e].details().hidden_type);
            if (e && !names_template_argument(of, name, e.value()))
                declares[i] = e;
            continue;
        }
        /* (a base's injected-class-name is a member of it, [class.pre]/2,
           as base_member_merge has it) */
        const Entity &bx = entity_table[of];
        if (of.name() == name && bx.kind == Entity::Kind::ClassType &&
            !of.instantiated())
            declares[i] = of;
    }
    Optional<sema::Declared> found;
    bool several = false, unsure = false;
    /* /3: type declarations replaced by the types they designate: two that
       designate different types (cv-qualifiers included: cwg306's X and
       Y<const X>::X) differ */
    bool types_only = true, distinct_types = false;
    QualifiedType first_type{};
    bool have_type = false;
    for (uint32_t i = 1; i < nodes.size(); i++) {
        if (!declares[i])
            continue;
        bool hidden = false;
        for (uint32_t j = 1; j < nodes.size() && !hidden; j++)
            if (j != i && declares[j] && subobject_reaches(nodes, edges, j, i))
                hidden = true;
        if (hidden)
            continue;
        sema::Declared e = declares[i].value();
        const Entity &d = entity_table[e];
        /* /3: type declarations are replaced by the types they designate
           (two typedef-names may designate one) */
        /* ... and using-declarations by the members they designate: a
           set analysis does not compare (a class's binding to another
           class's member) */
        bool designated = e != nodes[i].of && d.enclosing != nodes[i].of;
        /* (a member function template the class declares, held by its
           name, is a declaration of its own: LLVM's PassManagerInternal.h
           Checker<T> : CheckerBase, T, taking &Checker<T>::invalidate) */
        bool own_template = d.kind == Entity::Kind::None && !designated &&
                            member_function_template_of(e);
        bool type_declaration = !designated && !d.held_by_template &&
                                (d.kind == Entity::Kind::TypedefName ||
                                 d.kind == Entity::Kind::ClassType ||
                                 d.kind == Entity::Kind::Enumeration) &&
                                !depends_on_template_parameter(d.type);
        if (type_declaration) {
            if (have_type && !(first_type == d.type))
                distinct_types = true;
            if (!have_type)
                first_type = d.type;
            have_type = true;
        } else
            types_only = false;
        /* [class.member.lookup]/3: an imported enumerator designates one
           declaration. Its identity is already the one stored in e. */
        if ((designated && !e.as_enumerator()) ||
            (d.kind == Entity::Kind::None && !own_template) ||
            d.kind == Entity::Kind::TypedefName ||
            (d.kind == Entity::Kind::ClassType && d.instantiation))
            unsure = true;
        if (found && found.value() != e)
            several = true;
        if (!found)
            found = e;
    }
    proven = several && (!unsure || (types_only && distinct_types));
    if (several)
        return {};
    return found;
}

SemanticAnalysis::MemberFound
SemanticAnalysis::base_member_merge(sema::Class c, uint32_t name,
                                    bool &ambiguous, LookupFilter filter) const
{
    require_complete(c);
    const Entity &x = entity_table[c];
    Optional<sema::Declared> found;
    Optional<sema::Scope> found_in;
    Optional<sema::Scope> found_also_in;
    Optional<sema::Declared> found_of;
    for (sema::Base base_index : c.bases()) {
        const sema::Class of = base_index.cls();
        const MemberFound seen =
            class_member_found(of, name, ambiguous, filter);
        Optional<sema::Declared> one = seen.declared;
        Optional<sema::Scope> one_in = seen.bound_in;
        Optional<sema::Scope> one_also_in = seen.reachable_in;
        /* [class.pre]/2: a base's injected-class-name is a member of it
           (not of a specialization's here: before '<' it is the
           template's, [temp.local]/1) */
        const Entity &b = entity_table[of];
        if (!one && of.name() == name && b.kind == Entity::Kind::ClassType &&
            !of.instantiated())
            one = sema::Declared(of);
        /* [temp.local]/1: the injected-class-names of two specializations
           of one class template, as the template-name of a template-id,
           name that template ([class.member.lookup]/6's declaration sets
           do not differ): call<X>, call<Y> bases, `using call<X>::f` */
        bool same_template =
            one && found && one.value() != found.value() &&
            entity_table[one].kind == Entity::Kind::ClassType &&
            entity_table[found].kind == Entity::Kind::ClassType &&
            entity_table[one].name == name &&
            entity_table[found].name == name && class_template_of(one) &&
            class_template_of(one) == class_template_of(found);
        /* (direct bases that are the specializations: a name reached through another class has the access error) */
        if (same_template && class_template_of(of) == class_template_of(one) &&
            class_template_of(found_of) == class_template_of(found))
            continue;
        /* [impl.clang] declarations of types in different bases that
           denote the same type (a class, its injected-class-name, a
           typedef-name of it: CWG306) are not ambiguous */
        auto denoted = [&](Optional<sema::Declared> e) {
            Entity::Kind k = entity_table[e].kind;
            if (k != Entity::Kind::ClassType &&
                k != Entity::Kind::Enumeration &&
                k != Entity::Kind::TypedefName)
                return TypeIndex{};
            return entity_table[e].type.unqualified();
        };
        if (one && found && one.value() != found.value() && denoted(one) &&
            denoted(one) == denoted(found) && !entity_table[one].type.cv() &&
            !entity_table[found].type.cv())
            continue;
        if (one && found && one.value() != found.value()) {
            /* [class.member.lookup]/6.1: a declaration in a virtual base
               is hidden by one of a class derived from that base */
            auto hides = [&](Optional<sema::Declared> lower,
                             Optional<sema::Declared> upper) {
                Optional<sema::Class>
                    below = entity_table[lower].enclosing.as_class(),
                    above = entity_table[upper].enclosing.as_class();
                return below && above &&
                       virtual_base_of(below.value(), above.value()) &&
                       !nonvirtual_subobjects(c, above.value());
            };
            if (hides(found, one)) {
                one = found;
                one_in = found_in;
            } else if (!hides(one, found))
                ambiguous = true;
        }
        /* the same declaration through another base: [class.member.lookup]/6
           has the one set, and [class.access.base]/5.4 makes the name
           accessible when it is by one of the paths, but [impl.clang]
           clang keeps the binding of the first base that has it (D : A, B
           with a private using-declaration in A is an error whichever
           access B's has) */
        if (one && found && one.value() == found.value()) {
            /* (and the base it is reached through, if that path is the one
               that is accessible) */
            if (!found_also_in && one_in && one_in != found_in &&
                one_in->class_scope() &&
                accessible_named_in(c, one_in->to_class(), Access::Public))
                found_also_in = one_in;
        } else if (one) {
            found = one;
            found_in = one_in;
            found_also_in = one_also_in;
            found_of = sema::Declared(of);
        }
    }
    /* [class.pre]/2: C's own injected-class-name is a declaration of the
       name in C, so a base's of the same spelling is hidden (it is not
       bound in C's table; without such a base the enclosing scope finds
       the class) */
    if (found && found.value() != c && c.name() == name &&
        x.kind == Entity::Kind::ClassType && !c.instantiated()) {
        ambiguous = false;
        return {.declared = sema::Declared(c), .bound_in = {}};
    }
    return {
        .declared = found, .bound_in = found_in, .reachable_in = found_also_in};
}

/*
 * The glvalue m, of a class derived from base, as its base class
 * subobject: [expr.ref]/6.2 for each base on the way (a base subobject is
 * a member subobject, [intro.object]/2), the value category kept.
 * [class.access.base]/4: the base is accessible where an invented public
 * member of it would be: through a public base anywhere, through a
 * private or protected one in the derived class's own members and its
 * friends ([class.access.base]/5.2; further derived classes are not
 * analysed).
 */
AnalysisResult SemanticAnalysis::to_base(TokenIndex at, sema::Class base,
                                         ExpressionMeaning &m,
                                         bool check_access,
                                         bool ambiguity_error)
{
    for (;;) {
        sema::Scope c = scope_at(type_table[m.type.unqualified()].entity);
        if (c == base)
            return AnalysisResult::WellFormed;
        bool ambiguous = false;
        Optional<sema::Field> step = base_step(c.as_class(), base, ambiguous);
        /* [expr.ref]/6, [class.member.lookup]: a member of a complete
           class that c (complete) does not derive from is no member of c
           (a.bad::x() for an A a) */
        if (!step && !ambiguous &&
            entity_table[c].kind == Entity::Kind::ClassType &&
            entity_table[base].kind == Entity::Kind::ClassType &&
            entity_table[c].defined && entity_table[c].details().size &&
            base.defined() && base.complete() &&
            !base_subobjects(c.to_class(), base))
            return ill_formed_at_token(at,
                                       "the member named is a member of "
                                       "neither the class nor a base of it",
                                       "expr.ref");
        if (!step)
            return not_supported_because(
                current_declaration, "class.derived",
                "a conversion to a class for which no base step is found");
        if (ambiguous && (implicit_member_object || !ambiguity_error))
            return not_supported_because(
                current_declaration, "class.member.lookup",
                "a base subobject step, not a conversion, to a base reached "
                "ambiguously");
        if (ambiguous)
            return ill_formed_at_token(
                at,
                "if B is an ambiguous base class of D, a program that "
                "necessitates the conversion is ill-formed",
                "class.member.lookup");
        /* (base_step found one: both are classes) */
        const sema::Class cls = c.to_class();
        sema::Class derived = cls, to = base;
        if (!nonvirtual_subobjects(derived, to)) {
            /* through a virtual base: the virtual base base is, or the one
               with base among its non-virtual bases */
            Optional<sema::Class> v = virtual_route(derived, to);
            if (!v)
                return not_supported_because(current_declaration, "class.mi",
                                             "a conversion to a base with no "
                                             "route through a virtual base");
            VTRY(r, to_virtual_base(at, derived, v.value(), m, check_access));
            continue;
        }
        step = nonvirtual_step(derived, to).value();
        if (check_access && entity_table[step].access != Access::Public &&
            scope_of(access_enclosing_class()) != c && !in_friend_of(derived)) {
            const Optional<sema::Class> cur = access_enclosing_class();
            bool accessible = false;
            /* [class.access.nest]/1: a nested class is a member and has the
               same access rights as any other member. */
            for (sema::Scope s = scope_of(cur); !s.is_global() && !accessible;
                 s = s.parent())
                if (s == c)
                    accessible = true;
            /* [class.access.base]: a protected base is accessible in a
               derived class. */
            bool derived_ambiguous = false;
            if (!accessible && cur &&
                entity_table[step].access == Access::Protected &&
                base_step(cur, cls, derived_ambiguous) && !derived_ambiguous)
                accessible = true;
            if (!accessible) {
                if (cur)
                    return not_supported_because(
                        current_declaration, "class.access.base",
                        "a conversion in a member of some "
                        "class to a non-public base");
                {
                    VTRY(denied,
                         access_error(at,
                                      "a base class is accessible only if "
                                      "an invented public member of it is",
                                      "class.access.base"));
                }
            }
        }
        VTRY(r, nonvirtual_base_subobject(at, derived, step.value(), m));
    }
}

/*
 * [class.derived]/2: the base class subobject e of the glvalue m's class
 * itself (one of its direct base-specifiers' or its virtual bases'), as
 * the implicit members and a constructor's initialization of it name it:
 * no conversion, so no [conv.ptr]/3 ambiguity (a direct non-virtual base A
 * beside a virtual A, [class.base.init]/4's Example 2)
 */
AnalysisResult SemanticAnalysis::base_subobject_of(TokenIndex at, sema::Field e,
                                                   ExpressionMeaning &m)
{
    const sema::Scope c = scope_at(type_table[m.type.unqualified()].entity);
    /* (the class's own virtual base, which its constructors and implicit
       members initialize and destroy whatever the path's access) */
    Optional<sema::Class> derived = c.as_class(),
                          base = base_class_of(e).if_declared();
    if (!derived || !base)
        return not_supported_because(
            current_declaration, "class.derived",
            "a base class whose definition was not analysed");
    if (entity_table[e].virtual_base)
        return to_virtual_base(at, derived.value(), base.value(), m, false);
    return nonvirtual_base_subobject(at, derived.value(), e, m);
}

/* [expr.ref]/6.2: m, of class c, as its direct non-virtual base class
   subobject step */
AnalysisResult SemanticAnalysis::nonvirtual_base_subobject(TokenIndex at,
                                                           sema::Class c,
                                                           sema::Field step,
                                                           ExpressionMeaning &m)
{
    {
        ExpressionMeaning result;
        result.type =
            QualifiedType::make(step.type().unqualified(), m.type.cv());
        /* [expr.ref]/6.2: "If E1 is an lvalue, then E1.E2 is an lvalue;
           otherwise E1.E2 is an xvalue" */
        result.category = ValueCategory::Xvalue;
        if (m.category == ValueCategory::Lvalue)
            result.category = ValueCategory::Lvalue;
        result.evaluation = m.evaluation;
        /* a subobject of an aggregate's prvalue: as a member of it
           (member_access), the evaluator's to say */
        if (result.evaluation == Constness::Constant || aggregate_prvalue(m))
            result.evaluation = Constness::Unknown;
        if (entity_table[step].field != UINT32_MAX) {
            result.node = expression_node(SemanticNode::Kind::Member, result,
                                          at, m.node, step.index());
        } else {
            /* an empty base, at the object's address: *(B *)&object (an
               xvalue's object, or a prvalue's temporary materialized by
               [conv.rval]) */
            if (m.category == ValueCategory::Prvalue &&
                (aggregate_prvalue(m) || c.destructor())) {
                /* [basic.lval]/7, [class.temporary]/4: an aggregate's
                   prvalue or one with a destructor is held in a temporary
                   as a reference bound to it holds it: the glvalue the
                   reference refers to */
                ExpressionMeaning bound = m;
                VTRY(r,
                     reference_binding(
                         current_declaration, bound,
                         QualifiedType::make(
                             type_table.rvalue_reference_to(m.type), cv_none)));
                m.category = ValueCategory::Xvalue;
                m.evaluation = Constness::NotConstant;
                m.node = expression_node(SemanticNode::Kind::Indirection, m, at,
                                         bound.node);
            }
            ExpressionMeaning address;
            address.type =
                QualifiedType::make(type_table.pointer_to(m.type), cv_none);
            address.category = ValueCategory::Prvalue;
            address.evaluation = Constness::NotConstant;
            address.node = expression_node(SemanticNode::Kind::Address, address,
                                           at, m.node);
            address.type = QualifiedType::make(
                type_table.pointer_to(result.type), cv_none);
            converted(address, ConversionKind::DerivedToBase, step);
            result.node = expression_node(SemanticNode::Kind::Indirection,
                                          result, at, address.node);
        }
        m = result;
    }
    return AnalysisResult::WellFormed;
}

/*
 * [conv.ptr]/3: "A prvalue of type "pointer to cv D", where D is a complete
 * class type, can be converted to a prvalue of type "pointer to cv B",
 * where B is a base class of D.  If B is an inaccessible or ambiguous base
 * class of D, a program that necessitates this conversion is ill-formed.
 * The result of the conversion is a pointer to the base class subobject
 * of the derived class object.  The null pointer value is converted to the
 * null pointer value of the destination type."  m, a pointer to class
 * `from`, to a pointer to its base `to` (to's cv-qualified type in type).
 */
AnalysisResult SemanticAnalysis::pointer_to_base(TokenIndex at,
                                                 sema::Class from,
                                                 sema::Class to,
                                                 QualifiedType type,
                                                 ExpressionMeaning &m)
{
    bool ambiguous = false;
    if (!base_step(from, to, ambiguous))
        return not_supported_because(
            current_declaration, "class.derived",
            "a pointer conversion to a class for which no base step is found");
    /* (base_step found one: both are classes) */
    sema::Class derived = from, base = to;
    if (ambiguous)
        if (Optional<sema::Field> step =
                direct_base_by_microsoft_extension(derived, base)) {
            /* the direct base subobject itself, one step */
            m.type = type;
            converted(m, ConversionKind::DerivedToBase, step);
            return AnalysisResult::WellFormed;
        }
    if (ambiguous)
        return ill_formed_at_token(
            at,
            "if B is an inaccessible or ambiguous base class of D, a "
            "program that necessitates this conversion is ill-formed",
            "conv.ptr");
    if (!nonvirtual_subobjects(derived, base)) {
        /* [conv.ptr]/3 through a virtual base: its offset is the object's
           ([abi:vtable-components] vbase offset), the rest of the way
           constant offsets */
        Optional<sema::Class> v = virtual_route(derived, base);
        if (!v)
            return not_supported_because(current_declaration, "conv.ptr",
                                         "a pointer conversion to a base with "
                                         "no route through a virtual base");
        if (!virtual_base_accessible(derived, v.value()))
            return ill_formed_at_token(at,
                                       "if B is an inaccessible base class of "
                                       "D, a program that necessitates this "
                                       "conversion is ill-formed",
                                       "conv.ptr");
        Optional<sema::Field> subobject = virtual_base_of(derived, v.value());
        if (v.value() == base) {
            m.type = type;
            converted(m, ConversionKind::DerivedToBase, subobject);
            return AnalysisResult::WellFormed;
        }
        /* a base inside the virtual base: to the virtual base first, then
           the non-virtual path from it */
        m.type = QualifiedType::make(
            type_table.pointer_to(QualifiedType::make(
                entity_table[v->index()].type.unqualified(),
                type_table[type.unqualified()].operand.cv())),
            cv_none);
        converted(m, ConversionKind::DerivedToBase, subobject);
        return pointer_to_base(at, v.value(), to, type, m);
    }
    /* [conv.ptr]/3: "The result of the conversion is a pointer to the base
       class subobject of the derived class object.  The null pointer value
       is converted to the null pointer value of the destination type" */
    return pointer_along_path(at, derived, base, type, false, true, m);
}

/* [ext:microsoft_inaccessible_direct_base] clang's -fms-compatibility
   converts to a direct base that is ambiguous ("accessing inaccessible
   direct base ... is a Microsoft extension", a warning): the direct base
   subobject (a virtual base's entity of class from for a virtual one), 0
   when there is none or no such extension */
Optional<sema::Field>
SemanticAnalysis::direct_base_by_microsoft_extension(sema::Class from,
                                                     sema::Class to) const
{
    if (!tokens.files.behavior.microsoft_compatibility)
        return {};
    for (sema::Base b : from.bases()) {
        if (base_class_of(b) != to.index())
            continue;
        /* (only the ambiguity is overlooked: a public base) */
        if (b.access() != Access::Public)
            return {};
        if (entity_table[b].virtual_base)
            return field_or_none(index_of(virtual_base_of(from, to)));
        return field_or_none(b);
    }
    return {};
}

/* [conv.ptr]/3: "If B is an inaccessible or ambiguous base class of D, a
   program that necessitates this conversion is ill-formed": the direct
   non-virtual base step of class c */
AnalysisResult SemanticAnalysis::base_pointer_access(TokenIndex at,
                                                     sema::Class c,
                                                     sema::Field step)
{
    if (step.access() == Access::Public || access_enclosing_class() == c ||
        in_friend_of(c))
        return AnalysisResult::WellFormed;
    /* [class.access.base]/5: "an invented public member of B" accessible
       as a member of c here (a member or friend of c, a class nested in
       it, or of a class derived from it for a protected base) */
    if (access_enclosing_class() &&
        accessible_named_in(c, base_class_of(step), Access::Public))
        return AnalysisResult::WellFormed;
    return ill_formed_at_token(at,
                               "if B is an inaccessible base class of D, a "
                               "program that necessitates this conversion is "
                               "ill-formed",
                               "conv.ptr");
}

/*
 * [expr.static.cast]/11: "A prvalue of type "pointer to cv1 B", where B is
 * a class type, can be converted to a prvalue of type "pointer to cv2 D",
 * where D is a complete class derived from B, if cv2 is the same
 * cv-qualification as, or greater cv-qualification than, cv1.  If B is a
 * virtual base class of D or a base class of a virtual base class of D, or
 * if no valid standard conversion from "pointer to D" to "pointer to B"
 * exists, the program is ill-formed.  The null pointer value is converted
 * to the null pointer value of the destination type."  m, a pointer to
 * class from (B), to a pointer to its derived class to (D), of type type
 * (the caller checks the cv-qualifiers).
 */
AnalysisResult SemanticAnalysis::pointer_to_derived(TokenIndex at,
                                                    sema::Class from,
                                                    sema::Class to,
                                                    QualifiedType type,
                                                    ExpressionMeaning &m)
{
    /* "or if no valid standard conversion from "pointer to D" to "pointer
       to B" exists" ([conv.ptr]/3: "If B is an inaccessible or ambiguous
       base class of D, a program that necessitates this conversion is
       ill-formed") */
    if (base_subobjects(to, from) != 1)
        return ill_formed_at_token(at,
                                   "if no valid standard conversion from "
                                   "\"pointer to D\" to \"pointer to B\" "
                                   "exists, the program is ill-formed",
                                   "expr.static.cast");
    if (!nonvirtual_subobjects(to, from))
        return ill_formed_at_token(at,
                                   "if B is a virtual base class of D or a "
                                   "base class of a virtual base class of D, "
                                   "the program is ill-formed",
                                   "expr.static.cast");
    return pointer_along_path(at, to, from, type, true, true, m);
}

/*
 * The pointer m between class derived and its base on their one
 * non-virtual path, to a pointer of type type: to the base
 * ([conv.ptr]/3), or to the derived class if to_derived
 * ([expr.static.cast]/11), each base on the way accessible if access
 * ([expr.cast]/4: "the conversion is valid even if the base class is
 * inaccessible").  One conversion per base at a nonzero offset, the
 * lowering's addition or subtraction of that offset after a null check;
 * the bases at offset 0 on either side of it (the object's address) are
 * in the same conversion, and with none at a nonzero offset, one
 * conversion names the first base.
 */
AnalysisResult SemanticAnalysis::pointer_along_path(
    TokenIndex at, sema::Class derived, sema::Class base, QualifiedType type,
    bool to_derived, bool access, ExpressionMeaning &m)
{
    OwnedArray<sema::Field> steps;
    VTRY(r, accessible_path(at, derived, base, access, "conv.ptr", steps));
    /* the steps at a nonzero offset in the order the pointer passes
       them */
    OwnedArray<size_t> shifts;
    for (size_t k = 0; k < steps.size(); k++) {
        size_t i = k;
        if (to_derived)
            i = steps.size() - 1 - k;
        if (entity_table[steps[i]].details().offset)
            shifts.append(i);
    }
    ConversionKind kind = ConversionKind::DerivedToBase;
    if (to_derived)
        kind = ConversionKind::BaseToDerived;
    Qualifiers cv = type_table[type.unqualified()].operand.cv();
    if (shifts.empty()) {
        m.type = type;
        if (to_derived && m.evaluation == Constness::Constant)
            m.evaluation = Constness::Unknown;
        converted(m, kind, steps[0]);
        return AnalysisResult::WellFormed;
    }
    for (size_t k = 0; k < shifts.size(); k++) {
        m.type = type;
        if (k + 1 < shifts.size()) {
            /* the class the pointer reaches before the next such step:
               that step's derived class going up, its base going down */
            sema::Field next = steps[shifts[k + 1]];
            sema::Scope reached = entity_table[next].enclosing;
            if (to_derived)
                reached = base_class_of(next);
            m.type = QualifiedType::make(
                type_table.pointer_to(QualifiedType::make(
                    entity_table[reached].type.unqualified(), cv)),
                cv_none);
        }
        if (to_derived && m.evaluation == Constness::Constant)
            m.evaluation = Constness::Unknown;
        converted(m, kind, steps[shifts[k]]);
    }
    return AnalysisResult::WellFormed;
}

/* the non-virtual path from class derived to its base (unsupported, as
   subclause label, where there is none), each base on it accessible
   ([conv.ptr]/3, [conv.mem]/2) if access */
AnalysisResult SemanticAnalysis::accessible_path(TokenIndex at,
                                                 sema::Class derived,
                                                 sema::Class base, bool access,
                                                 const char *label,
                                                 OwnedArray<sema::Field> &steps)
{
    if (!nonvirtual_path(derived, base, steps))
        return not_supported_because(
            current_declaration, label,
            "a path to a base for which no non-virtual route is found");
    for (size_t i = 0; access && i < steps.size(); i++) {
        VTRY(r, base_pointer_access(
                    at, entity_table[steps[i]].enclosing.to_class(), steps[i]));
    }
    return AnalysisResult::WellFormed;
}

/* the direct non-virtual bases on the way from class c to its base, each
   the base of the class before it, outermost first; false if base is not
   a non-virtual base of c */
bool SemanticAnalysis::nonvirtual_path(sema::Class c, sema::Class base,
                                       OwnedArray<sema::Field> &steps) const
{
    while (c != base) {
        Optional<sema::Field> step = nonvirtual_step(c, base);
        if (!step)
            return false;
        steps.append(step.value());
        c = base_class_of(step.value());
    }
    return true;
}

/* [expr.cast]/4: one path from class c to its base, every base on it
   non-virtual */
bool SemanticAnalysis::single_nonvirtual_path(sema::Class c,
                                              sema::Class base) const
{
    return base_subobjects(c, base) == 1 && nonvirtual_step(c, base);
}

/* the direct non-virtual base of c through which a non-virtual path leads
   to base */
Optional<sema::Field> SemanticAnalysis::nonvirtual_step(sema::Class c,
                                                        sema::Class base) const
{
    for (sema::Base b : c.bases()) {
        if (entity_table[b].virtual_base)
            continue;
        Optional<sema::Class> of = base_class_of(b).if_declared();
        if (of &&
            (of.value() == base || nonvirtual_subobjects(of.value(), base)))
            return field_of(b);
    }
    return {};
}

/* the virtual base of c that is base or has base among its non-virtual
   bases (base reached through no non-virtual path), none if there is none */
Optional<sema::Class> SemanticAnalysis::virtual_route(sema::Class c,
                                                      sema::Class base) const
{
    for (sema::Class v : c.virtual_base_classes())
        if (v == base || nonvirtual_subobjects(v, base))
            return v;
    return {};
}

/* [class.access.base]/4 for virtual base v of c: some path to it public
   at each step (the first step any where c's members or friends name
   it) */
bool SemanticAnalysis::virtual_base_accessible(sema::Class c,
                                               sema::Class v) const
{
    auto walk = [&](auto &&self, sema::Class cur_class,
                    bool friend_of_derived) -> bool {
        bool inside = in_friend_of(cur_class);
        bool derived = inside || friend_of_derived;
        for (sema::Scope enc = scope_of(access_enclosing_class());
             !enc.is_global(); enc = enc.parent()) {
            if (entity_table[enc].kind != Entity::Kind::ClassType)
                continue;
            if (enc == cur_class.scope()) {
                inside = true;
                derived = true;
                break;
            }
            if (!derived &&
                base_subobjects(class_of(enc.index()), cur_class) > 0)
                derived = true;
        }
        for (sema::Base b : cur_class.bases()) {
            Access acc = b.access();
            if (acc == Access::Private && !inside)
                continue;
            if (acc == Access::Protected && !derived)
                continue;
            const sema::Class of = b.cls();
            if (of == v.index() && b.is_virtual())
                return true;
            Optional<sema::Class> below = of.if_declared();
            if (below && below.value() != v &&
                virtual_base_of(below.value(), v) &&
                self(self, below.value(), friend_of_derived || inside))
                return true;
        }
        return false;
    };
    return walk(walk, c, false);
}

/* whether a path of public bases leads from c to its virtual base v */
bool SemanticAnalysis::public_path_to(sema::Class c, sema::Class v) const
{
    for (sema::Base b : c.bases()) {
        if (b.access() != Access::Public)
            continue;
        Optional<sema::Class> of = base_class_of(b).if_declared();
        if (!of)
            continue;
        if (of.value() == v && entity_table[b].virtual_base)
            return true;
        if (of.value() != v && virtual_base_of(of.value(), v) &&
            public_path_to(of.value(), v))
            return true;
    }
    return false;
}

/*
 * The glvalue m of class c as its virtual base class subobject of class v
 * ([class.mi]/4): *(V *)((char *)&m + vbase offset), the offset read from
 * the object's virtual table ([abi:vtable-components]: "Virtual Base
 * (vbase) offsets are used to access the virtual bases of an object"),
 * the lowering's.
 */
AnalysisResult SemanticAnalysis::to_virtual_base(TokenIndex at, sema::Class c,
                                                 sema::Class v,
                                                 ExpressionMeaning &m,
                                                 bool check_access)
{
    /* (an xvalue is an object with an address as an lvalue is: libc++'s
       operator<<(basic_ostream&&, ...) on std::move(stream); a prvalue
       would be materialized first, not analysed) */
    /* [basic.lval]/7, [conv.rval]: a prvalue is materialized first, held
       as a reference bound to it holds it, and is then an xvalue
       (std::ofstream(f) << ...: a temporary stream's basic_ios) */
    if (m.category == ValueCategory::Prvalue) {
        ExpressionMeaning bound = m;
        VTRY(r, reference_binding(
                    current_declaration, bound,
                    QualifiedType::make(type_table.rvalue_reference_to(m.type),
                                        cv_none)));
        m.category = ValueCategory::Xvalue;
        m.evaluation = Constness::NotConstant;
        m.node =
            expression_node(SemanticNode::Kind::Indirection, m, at, bound.node);
    }
    ValueCategory category = m.category;
    if (category != ValueCategory::Lvalue && category != ValueCategory::Xvalue)
        return not_supported_because(
            current_declaration, "class.temporary",
            "a conversion of a non-glvalue to a virtual base");
    if (check_access && !virtual_base_accessible(c, v)) {
        VTRY(denied, access_error(at,
                                  "a base class is accessible only if an "
                                  "invented public member of it is",
                                  "class.access.base"));
    }
    ExpressionMeaning result;
    result.type = QualifiedType::make(
        entity_table[v.index()].type.unqualified(), m.type.cv());
    result.category = category;
    result.evaluation = Constness::NotConstant;
    ExpressionMeaning address;
    address.type = QualifiedType::make(type_table.pointer_to(m.type), cv_none);
    address.category = ValueCategory::Prvalue;
    address.evaluation = Constness::NotConstant;
    address.node =
        expression_node(SemanticNode::Kind::Address, address, at, m.node);
    address.type =
        QualifiedType::make(type_table.pointer_to(result.type), cv_none);
    converted(address, ConversionKind::DerivedToBase, virtual_base_of(c, v));
    result.node = expression_node(SemanticNode::Kind::Indirection, result, at,
                                  address.node);
    m = result;
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
