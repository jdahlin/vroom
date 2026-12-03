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
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

node_index parser::base_clause(scope_index derived)
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* : */
    if (!comma_list(syntax_kind::base_specifier_list,
                    [this, derived] { base_specifier(derived); }))
        return 0;
    return finish_node(syntax_kind::base_clause, mark, first);
}

/*
 *     base-specifier:
 *         attribute-specifier-seq_opt class-or-decltype
 *         attribute-specifier-seq_opt virtual access-specifier_opt class-or-decltype
 *         attribute-specifier-seq_opt access-specifier virtual_opt class-or-decltype
 *
 * A class-or-decltype alone passes through.
 */
node_index parser::base_specifier(scope_index derived)
{
    size_t mark = begin_node();
    token_index first = position;
    attribute_specifier_seq();
    if (failed())
        return 0;
    auto access = [&] {
        return accept(standard_keyword::private_) ||
               accept(standard_keyword::protected_) ||
               accept(standard_keyword::public_);
    };
    if (accept(standard_keyword::virtual_))
        access();
    else if (access())
        accept(standard_keyword::virtual_);
    /* class-or-decltype: a class template's name without a
       template-argument-list is a type-name only as the injected-class-name
       in its own scope ([temp.local]/1); a placeholder for a deduced class
       type is no base ([dcl.type.class.deduct]/2) */
    if (at_identifier() && !at(preprocessing_op_or_punc::LESS, 1) &&
        !at(preprocessing_op_or_punc::COLON_COLON, 1)) {
        scope_index found = 0;
        if (names.lookup_unqualified(tokens.identifier(position), found) ==
                name_kind::template_name &&
            !(found && names.encloses_current(found)))
            return violates("a template-argument-list after a class "
                            "template's name in a base-specifier",
                            "class.derived", position);
    }
    uint64_t before = names.dependent_found;
    scope_index base = 0;
    token_index name_first = position;
    class_or_decltype(&base);
    if (failed())
        return 0;
    bool concrete = names.dependent_found == before;
    /* [class.derived]/2, [class.mem]/6: the class's own name, in a template
       definition too (a simple-template-id may name another
       specialization, so only a name alone) */
    if (base && base == derived && position == name_first + 1 &&
        names.within_template())
        return violates("a class-name in a base-specifier shall not denote "
                        "the incompletely defined class it belongs to",
                        "class.derived", name_first);
    if (base)
        names.add_base(derived, base, concrete);
    if (!base && !concrete)
        names.set_dependent_base(derived);

    /* [class.member.lookup]: the specialization M<C> of such a template has
       C's members; the parser does not instantiate, so the classes its
       arguments name are searched */
    /* a base the parser cannot resolve to a class (an alias template's
       specialization: FixedInputValueNodeT<3, StringSlice> for
       FixedInputNodeTMixin<3, ValueNode, StringSlice>), or one derived from
       a dependent base: the classes among its arguments are searched too */
    if (!base || names.has_unresolved_base(base)) {
        add_argument_bases(derived, name_first, concrete);
        names.set_unknown_base(derived);
    }
    if (pending.size() == mark + 1)
        return 0;
    return finish_node(syntax_kind::base_specifier, mark, first);
}

void parser::add_argument_bases(scope_index derived, token_index first,
                                bool concrete)
{
    token_index end = position;
    bool arguments = false;
    /* [basic.lookup.qual]: a qualified name (AA::PointerInfo::State) is
       followed through its nested-name-specifier, and what it names is
       searched as an unqualified one is */
    scope_index qualifier = {};
    bool qualified = false;
    for (position = first; position < end; position++) {
        if (at(preprocessing_op_or_punc::LESS)) {
            arguments = true;
            qualified = false;
        }
        if (!arguments)
            continue;
        if (at(preprocessing_op_or_punc::COLON_COLON) && !qualified)
            qualifier = {};
        if (!at_identifier()) {
            if (!at(preprocessing_op_or_punc::COLON_COLON))
                qualified = false;
            continue;
        }
        bool nested = at(preprocessing_op_or_punc::COLON_COLON, 1);
        scope_index found = 0;
        name_kind kind = name_kind::not_declared;
        if (!qualified)
            kind = names.lookup_unqualified(tokens.identifier(position), found);
        else if (qualifier)
            kind = names.lookup_qualified(qualifier,
                                          tokens.identifier(position), found);
        if (nested) {
            /* (the next component is looked up in this one's scope) */
            qualified = true;
            qualifier = found;
            if (kind == name_kind::not_declared)
                qualifier = {};
            continue;
        }
        qualified = false;
        if ((kind == name_kind::type_name ||
             kind == name_kind::template_name) &&
            found && names.kind_of(found) == scope_kind::class_)
            names.add_base(derived, found, concrete);
    }
    position = end;
}

/*
 *     class-or-decltype:
 *         nested-name-specifier_opt type-name
 *         nested-name-specifier template simple-template-id
 *         decltype-specifier
 *
 * [class.derived]/2: "lookup for the
 * component name of the type-name or simple-template-id is type-only": the
 * name is a type-name whatever else it could name, so it is not looked up
 * as an expression's would be.  A type-name alone passes through.
 */
node_index parser::class_or_decltype(scope_index *region)
{
    *region = 0;
    size_t mark = begin_node();
    token_index first = position;
    if (at(standard_keyword::decltype_) &&
        !at(preprocessing_op_or_punc::COLON_COLON, group_end(1)))
        return decltype_specifier();
    scope_index scope = 0;
    bool known = false;
    node_index qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    bool dependent_qualifier = qualifier && qualifier_dependent;
    bool template_keyword = qualifier && accept(standard_keyword::template_);
    if (!at_identifier())
        return expected("a class-name", "class.derived");
    uint32_t name = tokens.identifier(position);
    size_t id_mark = begin_node();
    token_index id_first = position;
    add_token();
    scope_index found = 0;
    name_kind kind = name_kind::not_declared;
    if (!qualifier)
        kind = names.lookup_unqualified(name, found);
    else if (known)
        kind = names.lookup_qualified(scope, name, found);
    if (at(preprocessing_op_or_punc::LESS) &&
        (template_keyword || is_template_kind(kind) || (qualifier && !known))) {
        if (dependent_qualifier && !template_keyword)
            return violates("template before a dependent template-name",
                            "temp.names", id_first);
        template_id_rest(id_mark, id_first, syntax_kind::simple_template_id);
        if (failed())
            return 0;
        /* a specialization's members are the primary template's, as far
           as the parser knows them */
        if (kind == name_kind::template_name && found &&
            names.kind_of(found) == scope_kind::class_) {
            *region = found;
            /* [temp.expl.spec]/7: an explicit specialization has its own
               members: those of the one these arguments name */
            for (size_t i = specialization_regions.size(); i-- > 0;) {
                const specialization_region &r = specialization_regions[i];
                if (r.primary == found &&
                    same_template_id(r.first, id_first, r.end - r.first)) {
                    *region = r.region;
                    break;
                }
            }
        }
        if (!qualifier)
            return 0;
        return finish_node(syntax_kind::class_or_decltype, mark, first);
    }
    if (template_keyword)
        return expected("a simple-template-id after template", "class.derived");
    /* [class.derived]/2: a class-or-decltype names a class (a
       mem-initializer-id a class or member, [class.base.init]/2): a name
       lookup does not find may be declared where the parser kept the
       tokens, so the declaration is a later step's */
    /* a member of a base the parser does not know (a class template whose
       base is a built-in, a dependent base): it is in the class's scope
       for the semantic analysis, as after the nested-name-specifiers of an
       expression (nested_name_specifier) */
    bool in_class =
        qualifier && known && names.kind_of(scope) == scope_kind::class_;
    if (kind == name_kind::not_declared && (!qualifier || known) && !in_class) {
        unknown_name = true;
        return expected("a class-name", "class.derived");
    }
    if ((kind == name_kind::type_name || kind == name_kind::template_name) &&
        found && names.kind_of(found) == scope_kind::class_)
        *region = found;
    if (!qualifier)
        return 0;
    return finish_node(syntax_kind::class_or_decltype, mark, first);
}

/* ---- semantic analysis ---------------------------------------------- */

/*
 * [class.derived]/2: the class a base-specifier's class-or-decltype
 * denotes (base) and the token to report it at (id): a type-name, one
 * after a nested-name-specifier, or a simple-template-id naming a class
 * template's specialization ([temp.names]/1; decltype has no rules yet)
 */
analysis_result semantic_analysis::base_class_name(SyntaxElement name,
                                                   SyntaxRef n,
                                                   entity_index &base,
                                                   token_index &id)
{
    if (name.is(syntax_kind::simple_template_id)) {
        type_index t = 0;
        VTRY(r, template_type(name, 0, false, t));
        id = name.first_token();
        if (type_table[t].kind != type_kind::class_type)
            return not_supported_because(
                n, "class.derived",
                "a base simple-template-id that does not name a class type");
        base = type_table[t].entity;
        return analysis_result::well_formed;
    }
    if (name.is(syntax_kind::class_or_decltype) &&
        ((name.size() == 2 && name[0].is(syntax_kind::nested_name_specifier) &&
          name[1].is(syntax_kind::simple_template_id)) ||
         (name.size() == 3 && name[0].is(syntax_kind::nested_name_specifier) &&
          name[1].is(standard_keyword::template_) &&
          name[2].is(syntax_kind::simple_template_id)))) {
        type_index t = 0;
        uint32_t cv = 0;
        VTRY(r, qualified_type_name(name, t, cv));
        id = name[name.size() - 1].first_token();
        if (type_table[t].kind != type_kind::class_type)
            return not_supported_because(
                n, "class.derived",
                "a qualified base template-id that does not name a class type");
        base = type_table[t].entity;
        return analysis_result::well_formed;
    }
    /* [class.derived]: class-or-decltype's decltype-specifier */
    if (name.is(syntax_kind::decltype_specifier)) {
        qualified_type t;
        VTRY(r, decltype_type(name, t));
        id = name.first_token();
        if (type_table[t.unqualified()].kind != type_kind::class_type)
            return not_supported_because(
                n, "class.derived",
                "a base decltype-specifier that does not denote a class type");
        base = type_table[t.unqualified()].entity;
        /* [impl.clang] a closure type's base (or another unnamed
           class's): its layout is not reported as clang names it yet */
        if (!entity_table[base].name)
            return not_supported_because(n, "class.derived",
                                         "a base that is an unnamed class");
        return analysis_result::well_formed;
    }
    if (!name.is_token() && !name.is(syntax_kind::class_or_decltype))
        return not_supported_because(
            n, "class.derived",
            "a base specified by a node that is no class-or-decltype");
    size_t before = unsupported.size();
    analysis_result named = named_class(name, n, base, id);
    if (named == analysis_result::ill_formed)
        return named;
    if (named != analysis_result::well_formed) {
        /* a class whose definition was not analysed, a name not found */
        unsupported.resize(before);
        /* a base a refused declaration held: that declaration's reason */
        if (name.is_token() &&
            tokens[name.token()].kind == token_kind::identifier) {
            lookup_result found = lookup_unqualified(
                tokens.identifier(name.token()), lookup_filter::types);
            if (found.unknown) {
                analysis_result held = not_supported(
                    n, unknown_name_subclause(found, "class.derived"));
                name_lookup_detail(name.token(), found);
                return held;
            }
        }
        return not_supported_because(
            n, "class.derived",
            "a base name for which no analysed class was found");
    }
    return analysis_result::well_formed;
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
analysis_result semantic_analysis::base_clause(entity_index c, BaseClause n,
                                               standard_keyword key)
{
    /* [temp.spec]/6: a base-clause is checked */
    flag_set checked(explicit_declaration_names, false);
    /* [temp.variadic]/5.3: "In a base-specifier-list; the pattern is a
       base-specifier": a base-specifier followed by an ellipsis is one
       base per element of the packs it names (an instantiation's; in a
       template's own definition they are not known) */
    owned_array<SyntaxElement> listed;
    owned_array<bool> expanded;
    for (auto item : n.elements(1)) {
        if (!item.is(syntax_kind::base_specifier_list)) {
            listed.append(item);
            expanded.append(false);
            continue;
        }
        for (SyntaxElement one : item.elements()) {
            if (one.is(preprocessing_op_or_punc::COMMA))
                continue;
            if (one.is(preprocessing_op_or_punc::ELLIPSIS)) {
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
    owned_array<SyntaxElement> specifiers;
    /* each specifier's pack element, UINT32_MAX for none */
    owned_array<uint32_t> elements;
    /* the base class of a specifier that expands __builtin_dedup_pack,
       else none */
    owned_array<qualified_type> deduplicated;
    for (size_t i = 0; i < listed.size(); i++) {
        if (!expanded[i]) {
            specifiers.append(listed[i]);
            elements.append(UINT32_MAX);
            deduplicated.append(qualified_type());
            continue;
        }
        /* [ext:clang_builtin_templates] one base per type */
        if (SyntaxElement dedup = dedup_pack_pattern(listed[i])) {
            owned_array<qualified_type> types;
            bool dependent = false;
            VTRY(r, dedup_pack_types(dedup.index(), types, dependent));
            if (dependent)
                return not_supported_because(n, "temp.variadic",
                                             "a base-specifier pack expansion "
                                             "whose length is not known");
            for (qualified_type t : types) {
                if (type_table[t.unqualified()].kind != type_kind::class_type)
                    return not_supported_because(
                        n, "class.derived",
                        "a base of __builtin_dedup_pack that is no class");
                specifiers.append(listed[i]);
                elements.append(UINT32_MAX);
                deduplicated.append(t);
            }
            continue;
        }
        token_index first = listed[i].token(), end = first + 1;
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
            deduplicated.append(qualified_type());
        }
    }
    /* [class.derived]/2: "A class-or-decltype shall denote a (possibly
       cv-qualified) class type that is not an incompletely defined class
       ... During the lookup for a base class name, non-type names are
       ignored" (base_class_name).  All named first: a specialization
       instantiated here lists its own bases in class_bases, which must
       come before this class's range */
    owned_array<entity_index> named_bases;
    owned_array<token_index> named_ids;
    for (size_t si = 0; si < specifiers.size(); si++) {
        SyntaxElement name = specifiers[si];
        if (name.is(syntax_kind::base_specifier))
            name = name[name.size() - 1];
        token_index id = 0;
        entity_index base = 0;
        analysis_result named = analysis_result::well_formed;
        if (deduplicated[si].bits) {
            base = type_table[deduplicated[si].unqualified()].entity;
            id = name.first_token();
        } else {
            expansion_scope scope(*this, elements[si] != UINT32_MAX,
                                  elements[si]);
            named = base_class_name(name, n, base, id);
        }
        if (named != analysis_result::well_formed)
            return named;
        /* [class.derived]/2: complete each base before recording this class's
           first_base, since completing a base specialization appends its own
           entries to class_bases */
        /* ([temp.inst]/2: also a specialization whose instantiation was
           deferred to the end of the class it was named in) */
        complete_for_trait(base);
        /* (a member class declared with its specialization, deferred while
           an argument of that is being defined: a base requires it here,
           V8's struct SavedData : TemporaryRegisterScopeBase<Self>::SavedData)
         */
        if (base && !entity_table[base].details().size)
            define_deferred_member_class(base, true);
        named_bases.append(base);
        named_ids.append(id);
    }
    entity_table[c].set(&entity_details::first_base,
                        static_cast<uint32_t>(class_bases.size()));
    entity_table[c].set(&entity_details::base_count, 0);
    for (size_t si = 0; si < specifiers.size(); si++) {
        SyntaxElement specifier = specifiers[si];
        uint8_t access = 0;
        bool is_virtual = false;
        if (key == standard_keyword::class_)
            access = 2;
        SyntaxElement name = specifier;
        if (specifier.is(syntax_kind::base_specifier)) {
            auto b = specifier;
            name = b[b.size() - 1];
            for (uint32_t k = 0; k + 1 < b.size(); k++) {
                if (!b[k].is_token())
                    /* an attribute-specifier-seq */
                    return not_supported_because(
                        specifier.index(), "class.derived",
                        "a base-specifier with a part before the name that is "
                        "no keyword (such as an attribute)");
                switch (b[k].keyword()) {
                case standard_keyword::public_:
                    access = 0;
                    break;
                case standard_keyword::protected_:
                    access = 1;
                    break;
                case standard_keyword::private_:
                    access = 2;
                    break;
                case standard_keyword::virtual_:
                    is_virtual = true;
                    break;
                default:
                    return not_supported_because(
                        specifier.index(), "class.derived",
                        "a base-specifier with a keyword other than an access "
                        "specifier or virtual");
                }
            }
        }
        token_index id = named_ids[si];
        entity_index base = named_bases[si];
        const entity &bx = entity_table[base];
        /* (a class whose definition the analysis could not follow: not
           known to be incomplete) */
        if (!bx.details().size && bx.kind != entity_kind::class_type)
            return not_supported_because(
                specifier.index(), "class.derived",
                "a base that names no class type and has no size");
        if (!bx.details().size)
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
        for (uint32_t k = 0; k < entity_table[c].details().base_count; k++)
            if (entity_table[class_bases[entity_table[c].details().first_base +
                                         k]]
                    .type.unqualified() == bx.type.unqualified())
                return ill_formed_at_token(id,
                                           "a class shall not be specified as "
                                           "a direct base class of a derived "
                                           "class more than once",
                                           "class.mi");
        entity_index e = entity_table.make(entity_kind::variable, 0, c);
        entity_table[e].type = entity_table[base].type;
        entity_table[e].nonstatic_member = true;
        entity_table[e].base_subobject = true;
        entity_table[e].dependent_base = dependent_base_specifier(c, name);
        entity_table[e].defined = true;
        entity_table[e].access = access;
        entity_table[e].virtual_base = is_virtual;
        entity_table.add_declaration(e, current_declaration);
        if (is_virtual) {
            /* [class.mi]/4: no member of the class; its offset is in the
               complete object's layout */
            entity_table[e].field = UINT32_MAX;
        } else if (empty_class(base)) {
            /* [class.derived]/4 (Note): "A base class subobject may be of
               zero size": an empty class's ([abi:definitions]; a dynamic class
               has its virtual table pointer) */
            entity_table[e].field = UINT32_MAX;
        } else {
            entity_table[e].field = entity_table[c].member_count;
            /* (a class analysed since added its members after c's) */
            make_members_contiguous(c);
            class_members.append(e);
            entity_table[c].member_count++;
        }
        class_bases.append(e);
        entity_table[c].edit().base_count++;
    }
    /* [class.base.init]/13.1: the virtual base classes "in the order they
       appear on a depth-first left-to-right traversal of the directed
       acyclic graph of base classes": each base's own virtual bases, then
       the base if it is virtual, each class once */
    owned_array<entity_index> order;
    owned_array<entity_index> direct;
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        entity_index of = type_table[entity_table[b].type.unqualified()].entity;
        const entity &bx = entity_table[of];
        for (uint32_t k = 0; k < bx.details().virtual_base_count; k++) {
            entity_index v =
                class_virtual_bases[bx.details().first_virtual_base + k];
            entity_index vc =
                type_table[entity_table[v].type.unqualified()].entity;
            bool seen = false;
            for (entity_index o : order)
                seen = seen || o == vc;
            if (!seen) {
                order.append(vc);
                direct.append(0);
            }
        }
        if (!entity_table[b].virtual_base)
            continue;
        bool seen = false;
        for (size_t k = 0; k < order.size(); k++)
            if (order[k] == of) {
                seen = true;
                direct[k] = b;
            }
        if (!seen) {
            order.append(of);
            direct.append(b);
        }
    }
    uint32_t first = static_cast<uint32_t>(class_virtual_bases.size());
    for (size_t k = 0; k < order.size(); k++) {
        entity_index v = direct[k];
        if (!v) {
            /* an indirect virtual base: a subobject entity of its own */
            v = entity_table.make(entity_kind::variable, 0, c);
            entity_table[v].type = entity_table[order[k]].type;
            entity_table[v].nonstatic_member = true;
            entity_table[v].base_subobject = true;
            entity_table[v].virtual_base = true;
            entity_table[v].defined = true;
            entity_table[v].field = UINT32_MAX;
        }
        class_virtual_bases.append(v);
    }
    entity_table[c].set(&entity_details::first_virtual_base, first);
    entity_table[c].set(&entity_details::virtual_base_count,
                        static_cast<uint32_t>(order.size()));
    return analysis_result::well_formed;
}

entity_index semantic_analysis::virtual_base_of(entity_index c,
                                                entity_index v) const
{
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
        entity_index b =
            class_virtual_bases[x.details().first_virtual_base + i];
        if (type_table[entity_table[b].type.unqualified()].entity == v)
            return b;
    }
    return 0;
}

/* [abi:class-types] III "in inheritance graph order": each direct base in
   declaration order, a virtual one before its own virtual bases */
void semantic_analysis::virtual_bases_in_graph_order(
    entity_index c, owned_array<entity_index> &out) const
{
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        entity_index of = type_table[entity_table[b].type.unqualified()].entity;
        if (entity_table[b].virtual_base) {
            bool seen = false;
            for (entity_index o : out)
                seen = seen || o == of;
            if (!seen)
                out.append(of);
        }
        if (entity_table[of].details().virtual_base_count)
            virtual_bases_in_graph_order(of, out);
    }
}

uint32_t semantic_analysis::nonvirtual_subobjects(entity_index c,
                                                  entity_index base) const
{
    const entity &x = entity_table[c];
    uint32_t count = 0;
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        if (entity_table[b].virtual_base)
            continue;
        entity_index of = type_table[entity_table[b].type.unqualified()].entity;
        if (of == base)
            count++;
        count += nonvirtual_subobjects(of, base);
    }
    return count;
}

uint32_t semantic_analysis::base_subobjects(entity_index c,
                                            entity_index base) const
{
    uint32_t count = nonvirtual_subobjects(c, base);
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
        entity_index v =
            type_table[entity_table[class_virtual_bases
                                        [x.details().first_virtual_base + i]]
                           .type.unqualified()]
                .entity;
        if (v == base)
            count++;
        count += nonvirtual_subobjects(v, base);
    }
    return count;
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
bool semantic_analysis::dependent_base_specifier(entity_index c,
                                                 SyntaxElement name) const
{
    if (!entity_table[c].instantiation)
        return false;
    token_index first = name.token(), end = name.token() + 1;
    if (!name.is_token()) {
        first = name.first_token();
        end = name.end_token();
    }
    for (token_index t = first; t < end; t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        /* (a name after :: is a member's, not the parameter's) */
        if (t > first &&
            tokens[t - 1].kind == token_kind::operator_or_punctuator &&
            preprocessing_op_or_punc_primary(tokens[t - 1].op_or_punc) ==
                preprocessing_op_or_punc::COLON_COLON)
            continue;
        /* the class's own names before its members: the
           injected-class-name and the template-parameters' */
        entity_index e = entity_table.find(c, tokens.identifier(t));
        if (e && e != c)
            return true;
    }
    return false;
}

bool semantic_analysis::in_dependent_base_only(entity_index c, uint32_t name,
                                               bool &unknown) const
{
    unknown = false;
    const entity x = entity_table[c];
    bool dependent = false;
    for (uint32_t k = 0; k < x.details().base_count; k++)
        if (entity_table[class_bases[x.details().first_base + k]]
                .dependent_base)
            dependent = true;
    if (!dependent || entity_table.find(c, name))
        return false;
    bool in_dependent = false, in_other = false;
    for (uint32_t k = 0; k < x.details().base_count; k++) {
        const entity &b = entity_table[class_bases[x.details().first_base + k]];
        entity_index of = type_table[b.type.unqualified()].entity;
        bool ambiguous = false;
        entity_index e = class_member_lookup(of, name, ambiguous);
        if (!e && !ambiguous)
            continue;
        if (b.dependent_base)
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
 * [class.derived]/2: "A class B is a base class of a class D if it is a
 * direct base class of D or a direct base class of one of D's base
 * classes."  The direct base subobject of c through which base is
 * reached; ambiguous ([class.member.lookup]/6, [conv.ptr]/3) when two of
 * them lead to it.
 */
entity_index semantic_analysis::base_step(entity_index c, entity_index base,
                                          bool &ambiguous) const
{
    const entity &x = entity_table[c];
    entity_index found = 0;
    for (uint32_t i = 0; i < x.details().base_count && !found; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        entity_index of = type_table[entity_table[b].type.unqualified()].entity;
        if (of == base || base_subobjects(of, base))
            found = b;
    }
    if (found && base_subobjects(c, base) > 1)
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
bool semantic_analysis::names_template_argument(entity_index c, uint32_t name,
                                                entity_index e) const
{
    if (!entity_table[c].instantiation)
        return false;
    if (!entity_table[e].argument_bound && entity_table[e].enclosing == c)
        return false;
    const instantiation_record &record =
        instantiations[entity_table[c].instantiation];
    template_ref of = entity_table[record.template_entity].template_record;
    if (record.pattern)
        of = template_ref::from_number(record.pattern);
    const function_template &t = function_templates[of];
    for (uint32_t i = 0; i < t.parameter_count; i++)
        if (entity_table[template_parameter_entities[t.first_parameter + i]]
                .name == name)
            return true;
    return false;
}

entity_index semantic_analysis::class_member_lookup(entity_index c,
                                                    uint32_t name,
                                                    bool &ambiguous,
                                                    lookup_filter filter) const
{
    require_complete(c);
    if (entity_index e = declared_in(c, name, filter))
        if (!names_template_argument(c, name, e))
            return e;
    return base_member_lookup(c, name, ambiguous, filter);
}

entity_index semantic_analysis::base_member_lookup(entity_index c,
                                                   uint32_t name,
                                                   bool &ambiguous,
                                                   lookup_filter filter) const
{
    bool merged_ambiguous = false;
    entity_index found = base_member_merge(c, name, merged_ambiguous, filter);
    /* the merge compares the bases' results only: a declaration found
       through one base may hide what another base's lookup found
       ambiguous ([class.member.lookup]/6.1, Example 1's S(x,F)) */
    if (merged_ambiguous) {
        bool proven = false;
        if (filter == lookup_filter::any)
            if (entity_index one = dominant_member(c, name, proven))
                return one;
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
void semantic_analysis::subobject_graph(entity_index c,
                                        owned_array<SubobjectNode> &nodes,
                                        owned_array<uint32_t> &edges) const
{
    owned_array<entity_index> virtual_classes;
    owned_array<uint32_t> virtual_nodes, work;
    nodes.clear();
    edges.clear();
    nodes.append(SubobjectNode{c, 0, 0, false});
    work.append(0);
    while (!work.empty()) {
        uint32_t i = work.back();
        work.resize(work.size() - 1);
        entity_index of = nodes[i].of;
        require_complete(of);
        const entity &x = entity_table[of];
        uint32_t count = x.details().base_count;
        uint32_t first = static_cast<uint32_t>(edges.size());
        edges.extend(count);
        nodes[i].first_base = first;
        nodes[i].base_count = count;
        for (uint32_t k = 0; k < count; k++) {
            entity_index b = class_bases[x.details().first_base + k];
            entity_index base_of =
                type_table[entity_table[b].type.unqualified()].entity;
            uint32_t node = UINT32_MAX;
            if (entity_table[b].virtual_base)
                for (size_t v = 0; v < virtual_classes.size(); v++)
                    if (virtual_classes[v] == base_of)
                        node = virtual_nodes[v];
            if (node == UINT32_MAX) {
                node = static_cast<uint32_t>(nodes.size());
                nodes.append(
                    SubobjectNode{base_of, 0, 0, entity_table[b].virtual_base});
                work.append(node);
                if (entity_table[b].virtual_base) {
                    virtual_classes.append(base_of);
                    virtual_nodes.append(node);
                }
            }
            edges[first + k] = node;
        }
    }
}

/* whether node to is a base class subobject of node from (or it) */
bool semantic_analysis::subobject_reaches(
    const owned_array<SubobjectNode> &nodes, const owned_array<uint32_t> &edges,
    uint32_t from, uint32_t to) const
{
    owned_array<uint8_t> seen;
    owned_array<uint32_t> work;
    seen.resize(nodes.size());
    for (size_t k = 0; k < seen.size(); k++)
        seen[k] = 0;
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

entity_index semantic_analysis::dominant_member(entity_index c, uint32_t name,
                                                bool &proven) const
{
    owned_array<SubobjectNode> nodes;
    owned_array<uint32_t> edges;
    subobject_graph(c, nodes, edges);
    /* the declaration of name each subobject's class has (c's own left
       out: base_member_lookup's is of the bases) */
    owned_array<entity_index> declares;
    declares.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); i++) {
        entity_index of = nodes[i].of;
        declares[i] = {};
        if (!i)
            continue;
        if (entity_index e = entity_table.find(of, name)) {
            if (!names_template_argument(of, name, e))
                declares[i] = e;
            continue;
        }
        /* (a base's injected-class-name is a member of it, [class.pre]/2,
           as base_member_merge has it) */
        const entity &bx = entity_table[of];
        if (bx.name == name && bx.kind == entity_kind::class_type &&
            !bx.instantiation)
            declares[i] = of;
    }
    entity_index found = {};
    bool several = false, unsure = false;
    for (uint32_t i = 1; i < nodes.size(); i++) {
        if (!declares[i])
            continue;
        bool hidden = false;
        for (uint32_t j = 1; j < nodes.size() && !hidden; j++)
            if (j != i && declares[j] && subobject_reaches(nodes, edges, j, i))
                hidden = true;
        if (hidden)
            continue;
        entity_index e = declares[i];
        const entity &d = entity_table[e];
        /* /3: type declarations are replaced by the types they designate
           (two typedef-names may designate one) */
        /* ... and using-declarations by the members they designate: a
           set analysis does not compare (a class's binding to another
           class's member) */
        bool designated = e != nodes[i].of && d.enclosing != nodes[i].of;
        /* (a member function template the class declares, held by its
           name, is a declaration of its own: LLVM's PassManagerInternal.h
           Checker<T> : CheckerBase, T, taking &Checker<T>::invalidate) */
        bool own_template = d.kind == entity_kind::none && !designated &&
                            member_function_template_of(e);
        if (designated || (d.kind == entity_kind::none && !own_template) ||
            d.kind == entity_kind::typedef_name ||
            (d.kind == entity_kind::class_type && d.instantiation))
            unsure = true;
        if (found && found != e)
            several = true;
        if (!found)
            found = e;
    }
    proven = several && !unsure;
    if (several)
        return {};
    return found;
}

entity_index semantic_analysis::base_member_merge(entity_index c, uint32_t name,
                                                  bool &ambiguous,
                                                  lookup_filter filter) const
{
    require_complete(c);
    const entity &x = entity_table[c];
    entity_index found = 0;
    bool found_public = false;
    entity_index found_of = 0;
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index of =
            type_table[entity_table[class_bases[x.details().first_base + i]]
                           .type.unqualified()]
                .entity;
        entity_index one = class_member_lookup(of, name, ambiguous, filter);
        bool public_base =
            !entity_table[class_bases[x.details().first_base + i]].access;
        /* [class.pre]/2: a base's injected-class-name is a member of it
           (not of a specialization's here: before '<' it is the
           template's, [temp.local]/1) */
        const entity &b = entity_table[of];
        if (!one && b.name == name && b.kind == entity_kind::class_type &&
            !b.instantiation)
            one = of;
        /* [temp.local]/1: the injected-class-names of two specializations
           of one class template, as the template-name of a template-id,
           name that template ([class.member.lookup]/6's declaration sets
           do not differ): call<X>, call<Y> bases, `using call<X>::f` */
        bool same_template =
            one && found && one != found &&
            entity_table[one].kind == entity_kind::class_type &&
            entity_table[found].kind == entity_kind::class_type &&
            entity_table[one].name == name &&
            entity_table[found].name == name && class_template_of(one) &&
            class_template_of(one) == class_template_of(found);
        /* (direct bases that are the specializations, public: a name reached through another class or a private base has the access error) */
        if (same_template && public_base && found_public &&
            class_template_of(of) == class_template_of(one) &&
            class_template_of(found_of) == class_template_of(found))
            continue;
        if (one && found && one != found) {
            /* [class.member.lookup]/6.1: a declaration in a virtual base
               is hidden by one of a class derived from that base */
            auto hides = [&](entity_index lower, entity_index upper) {
                entity_index below = entity_table[lower].enclosing;
                entity_index above = entity_table[upper].enclosing;
                return virtual_base_of(below, above) &&
                       !nonvirtual_subobjects(c, above);
            };
            if (hides(found, one))
                one = found;
            else if (!hides(one, found))
                ambiguous = true;
        }
        if (one) {
            found = one;
            found_of = of;
            found_public = public_base;
        }
    }
    /* [class.pre]/2: C's own injected-class-name is a declaration of the
       name in C, so a base's of the same spelling is hidden (it is not
       bound in C's table; without such a base the enclosing scope finds
       the class) */
    if (found && found != c && x.name == name &&
        x.kind == entity_kind::class_type && !x.instantiation) {
        ambiguous = false;
        return c;
    }
    return found;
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
analysis_result semantic_analysis::to_base(token_index at, entity_index base,
                                           expression_meaning &m,
                                           bool check_access,
                                           bool ambiguity_error)
{
    for (;;) {
        entity_index c = type_table[m.type.unqualified()].entity;
        if (c == base)
            return analysis_result::well_formed;
        bool ambiguous = false;
        entity_index step = base_step(c, base, ambiguous);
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
        if (!nonvirtual_subobjects(c, base)) {
            /* through a virtual base: the virtual base base is, or the one
               with base among its non-virtual bases */
            entity_index v = virtual_route(c, base);
            if (!v)
                return not_supported_because(current_declaration, "class.mi",
                                             "a conversion to a base with no "
                                             "route through a virtual base");
            VTRY(r, to_virtual_base(at, c, v, m));
            continue;
        }
        step = nonvirtual_step(c, base);
        if (check_access && entity_table[step].access && current_class() != c &&
            !in_friend_of(c)) {
            entity_index cur = current_class();
            bool accessible = false;
            /* [class.access.nest]/1: a nested class is a member and has the
               same access rights as any other member. */
            for (entity_index s = cur; s && !accessible;
                 s = entity_table[s].enclosing)
                if (s == c)
                    accessible = true;
            /* [class.access.base]: a protected base is accessible in a
               derived class. */
            bool derived_ambiguous = false;
            if (!accessible && cur && entity_table[step].access == 1 &&
                base_step(cur, c, derived_ambiguous) && !derived_ambiguous)
                accessible = true;
            if (!accessible) {
                if (cur)
                    return not_supported_because(
                        current_declaration, "class.access.base",
                        "a conversion in a member of some "
                        "class to a non-public base");
                return ill_formed_at_token(at,
                                           "a base class is accessible only if "
                                           "an invented public member of it is",
                                           "class.access.base");
            }
        }
        VTRY(r, nonvirtual_base_subobject(at, c, step, m));
    }
}

/*
 * [class.derived]/2: the base class subobject e of the glvalue m's class
 * itself (one of its direct base-specifiers' or its virtual bases'), as
 * the implicit members and a constructor's initialization of it name it:
 * no conversion, so no [conv.ptr]/3 ambiguity (a direct non-virtual base A
 * beside a virtual A, [class.base.init]/4's Example 2)
 */
analysis_result semantic_analysis::base_subobject_of(token_index at,
                                                     entity_index e,
                                                     expression_meaning &m)
{
    entity_index c = type_table[m.type.unqualified()].entity;
    if (entity_table[e].virtual_base)
        return to_virtual_base(
            at, c, type_table[entity_table[e].type.unqualified()].entity, m);
    return nonvirtual_base_subobject(at, c, e, m);
}

/* [expr.ref]/6.2: m, of class c, as its direct non-virtual base class
   subobject step */
analysis_result semantic_analysis::nonvirtual_base_subobject(
    token_index at, entity_index c, entity_index step, expression_meaning &m)
{
    {
        expression_meaning result;
        result.type = qualified_type::make(
            entity_table[step].type.unqualified(), m.type.cv());
        /* [expr.ref]/6.2: "If E1 is an lvalue, then E1.E2 is an lvalue;
           otherwise E1.E2 is an xvalue" */
        result.category = value_category::xvalue;
        if (m.category == value_category::lvalue)
            result.category = value_category::lvalue;
        result.evaluation = m.evaluation;
        if (result.evaluation == constness::constant)
            result.evaluation = constness::unknown;
        if (entity_table[step].field != UINT32_MAX) {
            result.node = expression_node(semantic_kind::member, result, at,
                                          m.node, step.index());
        } else {
            /* an empty base, at the object's address: *(B *)&object (an
               xvalue's object, or a prvalue's temporary materialized by
               [conv.rval]) */
            if (m.category == value_category::prvalue &&
                (aggregate_prvalue(m) ||
                 entity_table[c].details().destructor)) {
                /* [basic.lval]/7, [class.temporary]/4: an aggregate's
                   prvalue or one with a destructor is held in a temporary
                   as a reference bound to it holds it: the glvalue the
                   reference refers to */
                expression_meaning bound = m;
                VTRY(r,
                     reference_binding(
                         current_declaration, bound,
                         qualified_type::make(
                             type_table.rvalue_reference_to(m.type), cv_none)));
                m.category = value_category::xvalue;
                m.evaluation = constness::not_constant;
                m.node = expression_node(semantic_kind::indirection, m, at,
                                         bound.node);
            }
            expression_meaning address;
            address.type =
                qualified_type::make(type_table.pointer_to(m.type), cv_none);
            address.category = value_category::prvalue;
            address.evaluation = constness::not_constant;
            address.node =
                expression_node(semantic_kind::address, address, at, m.node);
            address.type = qualified_type::make(
                type_table.pointer_to(result.type), cv_none);
            converted(address, conversion_kind::derived_to_base);
            semantics[address.node].set_entity_b(step);
            result.node = expression_node(semantic_kind::indirection, result,
                                          at, address.node);
        }
        m = result;
    }
    return analysis_result::well_formed;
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
analysis_result semantic_analysis::pointer_to_base(token_index at,
                                                   entity_index from,
                                                   entity_index to,
                                                   qualified_type type,
                                                   expression_meaning &m)
{
    bool ambiguous = false;
    if (!base_step(from, to, ambiguous))
        return not_supported_because(
            current_declaration, "class.derived",
            "a pointer conversion to a class for which no base step is found");
    if (ambiguous)
        if (entity_index step = direct_base_by_microsoft_extension(from, to)) {
            /* the direct base subobject itself, one step */
            m.type = type;
            converted(m, conversion_kind::derived_to_base);
            if (m.node)
                semantics[m.node].set_entity_b(step);
            return analysis_result::well_formed;
        }
    if (ambiguous)
        return ill_formed_at_token(
            at,
            "if B is an inaccessible or ambiguous base class of D, a "
            "program that necessitates this conversion is ill-formed",
            "conv.ptr");
    if (!nonvirtual_subobjects(from, to)) {
        /* [conv.ptr]/3 through a virtual base: its offset is the object's
           ([abi:vtable-components] vbase offset), the rest of the way
           constant offsets */
        entity_index v = virtual_route(from, to);
        if (!v)
            return not_supported_because(current_declaration, "conv.ptr",
                                         "a pointer conversion to a base with "
                                         "no route through a virtual base");
        if (!virtual_base_accessible(from, v)) {
            if (current_class())
                return not_supported_because(
                    current_declaration, "class.access.base",
                    "a pointer conversion in a member of some class to an "
                    "inaccessible virtual base");
            return ill_formed_at_token(at,
                                       "if B is an inaccessible base class of "
                                       "D, a program that necessitates this "
                                       "conversion is ill-formed",
                                       "conv.ptr");
        }
        if (v == to) {
            m.type = type;
            converted(m, conversion_kind::derived_to_base);
            if (m.node)
                semantics[m.node].set_entity_b(virtual_base_of(from, v));
            return analysis_result::well_formed;
        }
        /* a base inside the virtual base: to the virtual base first, then
           the non-virtual path from it */
        m.type = qualified_type::make(
            type_table.pointer_to(qualified_type::make(
                entity_table[v].type.unqualified(),
                type_table[type.unqualified()].operand.cv())),
            cv_none);
        converted(m, conversion_kind::derived_to_base);
        if (m.node)
            semantics[m.node].set_entity_b(virtual_base_of(from, v));
        return pointer_to_base(at, v, to, type, m);
    }
    /* [conv.ptr]/3: "The result of the conversion is a pointer to the base
       class subobject of the derived class object.  The null pointer value
       is converted to the null pointer value of the destination type" */
    return pointer_along_path(at, from, to, type, false, true, m);
}

/* [ext:microsoft_inaccessible_direct_base] clang's -fms-compatibility
   converts to a direct base that is ambiguous ("accessing inaccessible
   direct base ... is a Microsoft extension", a warning): the direct base
   subobject (a virtual base's entity of class from for a virtual one), 0
   when there is none or no such extension */
entity_index
semantic_analysis::direct_base_by_microsoft_extension(entity_index from,
                                                      entity_index to) const
{
    if (!tokens.files.behavior.microsoft_compatibility)
        return {};
    const entity &x = entity_table[from];
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        if (type_table[entity_table[b].type.unqualified()].entity != to)
            continue;
        /* (only the ambiguity is overlooked: a public base) */
        if (entity_table[b].access)
            return {};
        if (entity_table[b].virtual_base)
            return virtual_base_of(from, to);
        return b;
    }
    return {};
}

/* [conv.ptr]/3: "If B is an inaccessible or ambiguous base class of D, a
   program that necessitates this conversion is ill-formed": the direct
   non-virtual base step of class c */
analysis_result semantic_analysis::base_pointer_access(token_index at,
                                                       entity_index c,
                                                       entity_index step)
{
    if (!entity_table[step].access || current_class() == c || in_friend_of(c))
        return analysis_result::well_formed;
    if (current_class())
        return not_supported_because(current_declaration, "class.access.base",
                                     "a pointer conversion in a member of some "
                                     "class to a non-public direct base");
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
analysis_result semantic_analysis::pointer_to_derived(token_index at,
                                                      entity_index from,
                                                      entity_index to,
                                                      qualified_type type,
                                                      expression_meaning &m)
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
analysis_result semantic_analysis::pointer_along_path(
    token_index at, entity_index derived, entity_index base,
    qualified_type type, bool to_derived, bool access, expression_meaning &m)
{
    owned_array<entity_index> steps;
    VTRY(r, accessible_path(at, derived, base, access, "conv.ptr", steps));
    /* the steps at a nonzero offset in the order the pointer passes
       them */
    owned_array<size_t> shifts;
    for (size_t k = 0; k < steps.size(); k++) {
        size_t i = k;
        if (to_derived)
            i = steps.size() - 1 - k;
        if (entity_table[steps[i]].details().offset)
            shifts.append(i);
    }
    conversion_kind kind = conversion_kind::derived_to_base;
    if (to_derived)
        kind = conversion_kind::base_to_derived;
    uint32_t cv = type_table[type.unqualified()].operand.cv();
    if (shifts.empty()) {
        m.type = type;
        if (to_derived && m.evaluation == constness::constant)
            m.evaluation = constness::unknown;
        converted(m, kind);
        if (m.node)
            semantics[m.node].set_entity_b(steps[0]);
        return analysis_result::well_formed;
    }
    for (size_t k = 0; k < shifts.size(); k++) {
        m.type = type;
        if (k + 1 < shifts.size()) {
            /* the class the pointer reaches before the next such step:
               that step's derived class going up, its base going down */
            entity_index next = steps[shifts[k + 1]];
            entity_index reached = entity_table[next].enclosing;
            if (to_derived)
                reached =
                    type_table[entity_table[next].type.unqualified()].entity;
            m.type = qualified_type::make(
                type_table.pointer_to(qualified_type::make(
                    entity_table[reached].type.unqualified(), cv)),
                cv_none);
        }
        if (to_derived && m.evaluation == constness::constant)
            m.evaluation = constness::unknown;
        converted(m, kind);
        if (m.node)
            semantics[m.node].set_entity_b(steps[shifts[k]]);
    }
    return analysis_result::well_formed;
}

/* the non-virtual path from class derived to its base (unsupported, as
   subclause label, where there is none), each base on it accessible
   ([conv.ptr]/3, [conv.mem]/2) if access */
analysis_result semantic_analysis::accessible_path(
    token_index at, entity_index derived, entity_index base, bool access,
    const char *label, owned_array<entity_index> &steps)
{
    if (!nonvirtual_path(derived, base, steps))
        return not_supported_because(
            current_declaration, label,
            "a path to a base for which no non-virtual route is found");
    for (size_t i = 0; access && i < steps.size(); i++) {
        VTRY(r, base_pointer_access(at, entity_table[steps[i]].enclosing,
                                    steps[i]));
    }
    return analysis_result::well_formed;
}

/* the direct non-virtual bases on the way from class c to its base, each
   the base of the class before it, outermost first; false if base is not
   a non-virtual base of c */
bool semantic_analysis::nonvirtual_path(entity_index c, entity_index base,
                                        owned_array<entity_index> &steps) const
{
    while (c != base) {
        entity_index step = nonvirtual_step(c, base);
        if (!step)
            return false;
        steps.append(step);
        c = type_table[entity_table[step].type.unqualified()].entity;
    }
    return true;
}

/* [expr.cast]/4: one path from class c to its base, every base on it
   non-virtual */
bool semantic_analysis::single_nonvirtual_path(entity_index c,
                                               entity_index base) const
{
    owned_array<entity_index> steps;
    return base_subobjects(c, base) == 1 && nonvirtual_path(c, base, steps);
}

/* the direct non-virtual base of c through which a non-virtual path leads
   to base */
entity_index semantic_analysis::nonvirtual_step(entity_index c,
                                                entity_index base) const
{
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        if (entity_table[b].virtual_base)
            continue;
        entity_index of = type_table[entity_table[b].type.unqualified()].entity;
        if (of == base || nonvirtual_subobjects(of, base))
            return b;
    }
    return 0;
}

/* the virtual base of c that is base or has base among its non-virtual
   bases (base reached through no non-virtual path), 0 if none */
entity_index semantic_analysis::virtual_route(entity_index c,
                                              entity_index base) const
{
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().virtual_base_count; i++) {
        entity_index v =
            type_table[entity_table[class_virtual_bases
                                        [x.details().first_virtual_base + i]]
                           .type.unqualified()]
                .entity;
        if (v == base || nonvirtual_subobjects(v, base))
            return v;
    }
    return 0;
}

/* [class.access.base]/4 for virtual base v of c: some path to it public
   at each step (the first step any where c's members or friends name
   it) */
bool semantic_analysis::virtual_base_accessible(entity_index c,
                                                entity_index v) const
{
    bool inside = current_class() == c || in_friend_of(c);
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        if (entity_table[b].access && !inside)
            continue;
        entity_index of = type_table[entity_table[b].type.unqualified()].entity;
        if (of == v && entity_table[b].virtual_base)
            return true;
        if (of != v && virtual_base_of(of, v) && public_path_to(of, v))
            return true;
    }
    return false;
}

/* whether a path of public bases leads from c to its virtual base v */
bool semantic_analysis::public_path_to(entity_index c, entity_index v) const
{
    const entity &x = entity_table[c];
    for (uint32_t i = 0; i < x.details().base_count; i++) {
        entity_index b = class_bases[x.details().first_base + i];
        if (entity_table[b].access)
            continue;
        entity_index of = type_table[entity_table[b].type.unqualified()].entity;
        if (of == v && entity_table[b].virtual_base)
            return true;
        if (of != v && virtual_base_of(of, v) && public_path_to(of, v))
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
analysis_result semantic_analysis::to_virtual_base(token_index at,
                                                   entity_index c,
                                                   entity_index v,
                                                   expression_meaning &m)
{
    /* (an xvalue is an object with an address as an lvalue is: libc++'s
       operator<<(basic_ostream&&, ...) on std::move(stream); a prvalue
       would be materialized first, not analysed) */
    /* [basic.lval]/7, [conv.rval]: a prvalue is materialized first, held
       as a reference bound to it holds it, and is then an xvalue
       (std::ofstream(f) << ...: a temporary stream's basic_ios) */
    if (m.category == value_category::prvalue) {
        expression_meaning bound = m;
        VTRY(r, reference_binding(
                    current_declaration, bound,
                    qualified_type::make(type_table.rvalue_reference_to(m.type),
                                         cv_none)));
        m.category = value_category::xvalue;
        m.evaluation = constness::not_constant;
        m.node = expression_node(semantic_kind::indirection, m, at, bound.node);
    }
    value_category category = m.category;
    if (category != value_category::lvalue &&
        category != value_category::xvalue)
        return not_supported_because(
            current_declaration, "class.temporary",
            "a conversion of a non-glvalue to a virtual base");
    if (!virtual_base_accessible(c, v)) {
        if (current_class())
            return not_supported_because(
                current_declaration, "class.access.base",
                "a conversion in a member of some class to an inaccessible "
                "virtual base");
        return ill_formed_at_token(at,
                                   "a base class is accessible only if an "
                                   "invented public member of it is",
                                   "class.access.base");
    }
    expression_meaning result;
    result.type =
        qualified_type::make(entity_table[v].type.unqualified(), m.type.cv());
    result.category = category;
    result.evaluation = constness::not_constant;
    expression_meaning address;
    address.type = qualified_type::make(type_table.pointer_to(m.type), cv_none);
    address.category = value_category::prvalue;
    address.evaluation = constness::not_constant;
    address.node = expression_node(semantic_kind::address, address, at, m.node);
    address.type =
        qualified_type::make(type_table.pointer_to(result.type), cv_none);
    converted(address, conversion_kind::derived_to_base);
    semantics[address.node].set_entity_b(virtual_base_of(c, v));
    result.node =
        expression_node(semantic_kind::indirection, result, at, address.node);
    m = result;
    return analysis_result::well_formed;
}

} // namespace cplusplus
