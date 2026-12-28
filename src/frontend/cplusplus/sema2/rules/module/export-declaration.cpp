/*
 * export-declaration.cpp: [module.unit] Module units and purviews,
 * [module.interface] Export declaration.
 *
 *     module-declaration:
 *         export-keyword_opt module-keyword module-name module-partition_opt attribute-specifier-seq_opt ;
 *
 *     export-declaration:
 *         export declaration
 *         export { declaration-seq_opt }
 *         export-keyword module-import-declaration
 *
 * As P2615R1 amends [module.interface]/3, a defect report against C++20
 * that clang follows: an exported declaration need not declare a name.
 */
module;

module cplusplus;

import :internal;
import :rules_module;
import :rules_declaration;
import :model;

extern "C++" {

namespace cplusplus::sema2
{

/* [module.unit]/1: the module's name as its diagnostics write it: the
   identifiers and dots of its module-name, and of its partition */
template <typename Written>
static Name module_name(Context &context, Written written)
{
    OwnedBuffer spelled;
    if (written.module_name())
        context.tokens_spelled(written.module_name(), spelled.get());
    else if (SyntaxElement identifier = syntax::module_identifier(written))
        context.spelling(identifier, spelled.get());
    if (written.module_partition())
        context.tokens_spelled(written.module_partition(), spelled.get());
    common::buffer_append(spelled.get(), "", 1);
    return context.name_of(spelled.data());
}

void ModuleRules::purview(ModuleDeclaration written)
{
    (void)attributes(context, written.attribute_specifier_seq(),
                     AttributeSubject::Nothing);
    ModuleUnitPart part = ModuleUnitPart::Implementation;
    if (syntax::is_interface(written))
        part = ModuleUnitPart::Interface;
    else if (written.module_partition())
        part = ModuleUnitPart::Partition;
    context.enter_module(part, module_name(context, written));
    /* [module.unit]/8: "A module-declaration that contains neither an
       export-keyword nor a module-partition implicitly imports the primary
       module interface unit of the module" */
    if (part == ModuleUnitPart::Implementation)
        import(written, written.imported_unit(), *context.module_name());
    context.enter_module_text(written.end_token());
}

void ModuleRules::import_declaration(ModuleImportDeclaration written)
{
    import(written, written.imported_unit(), module_name(context, written));
}

void ModuleRules::private_fragment(PrivateModuleFragment)
{
    if (auto module = context.module_name())
        context.enter_module(ModuleUnitPart::Private, *module);
}

void ModuleRules::define_tables(Scope region)
{
    for (Declaration d : region) {
        if (auto inner = d.as_namespace()) {
            define_tables(inner->members());
        } else if (auto c = d.as_class()) {
            if (c->has_module_tables() && !context.is_other_units(*c))
                context.mark_constructed(*c, d.where(),
                                         ObjectUse::MadeAndDestroyed);
            if (c->is_defined())
                define_tables(c->members());
        }
    }
}

/* /1: "An export-declaration shall appear only at namespace scope and only in
   the purview of a module interface unit.  An export-declaration shall not
   appear directly or indirectly within an unnamed namespace or a
   private-module-fragment" (clang's words); one that may not be here exports
   nothing, and what it holds is analysed */
static Checked may_export(Context &context, ExportDeclaration written)
{
    if (context.module_part() == ModuleUnitPart::Private)
        return context.ill_formed(written, "module.interface",
                                  "export declaration cannot be used in a "
                                  "private module fragment");
    if (context.module_part() != ModuleUnitPart::Interface)
        return context.ill_formed(written, "module.interface",
                                  "export declaration can only be used within "
                                  "a module interface");
    if (context.scope().in_unnamed_namespace())
        return context.ill_formed(written, "module.interface",
                                  "export declaration appears within "
                                  "anonymous namespace");
    return done;
}

void ModuleRules::export_declaration(ExportDeclaration written)
{
    ExportedDeclarations exported(
        context, static_cast<bool>(may_export(context, written)));
    syntax::LinkageBody body = syntax::linkage_body(written);
    if (!body.contained)
        return;
    if (!body.braced) {
        DeclarationRules(context).declaration(
            syntax::Declaration(body.contained));
        return;
    }
    for (syntax::Declaration d : DeclarationSeq(body.contained).declarations())
        DeclarationRules(context).declaration(d);
}

/* the name an exported declaration is told by: an anonymous union's object
   has none, and is told by the union's first member */
static Name shown_name(Declaration declared)
{
    if (auto object = declared.as_variable();
        object && declared.name() == Name(0))
        if (auto c = object->type().as_class())
            for (Declaration member : c->members().members_after(none_value))
                if (member.as_data_member())
                    return member.name();
    return declared.name();
}

/* [module.interface]/3: "it shall not declare a name with internal linkage"
   (a member of an unnamed namespace is that namespace's error) */
void ModuleRules::exported_names(Optional<Declaration> last)
{
    /* ([impl.clang]: nor of what a linkage-specification holds, though
       [module.interface]/9's note says so) */
    if (context.scope().in_unnamed_namespace() || !context.attaches_to_module())
        return;
    for (Declaration declared : context.scope().members_after(last))
        if (declared.declared_internal() && !(shown_name(declared) == Name(0)))
            context.ill_formed(declared.where(), "module.interface",
                               "declaration of '{}' with internal linkage "
                               "cannot be exported",
                               shown_name(declared));
}

/* the region a declaration being analysed is in (a template's is analysed in
   its parameters' region) */
static Scope declaring_region(const Context &context)
{
    Scope around = context.scope();
    while (around.is_template_parameters())
        around = *around.enclosing();
    return around;
}

static bool at_namespace_scope(const Context &context)
{
    return declaring_region(context).kind() == ScopeKind::Namespace;
}

/* [module.interface]/5: of an exported using-declaration, "all entities to
   which all of the using-declarators ultimately refer (if any) shall have been
   introduced with a name having external linkage" (its note 1: not so of a
   typedef-name) */
Checked ModuleRules::exported_target(SyntaxElement id, Declaration target)
{
    /* (a function body's and a class's own are not exported) */
    if (!context.exports() || target.as_type_alias() ||
        !at_namespace_scope(context))
        return done;
    const char *linkage = "";
    /* ([basic.link]/3.3: "a data member of an anonymous union") */
    if (target.has_internal_linkage() || target.as_data_member())
        linkage = "internal";
    else if (target.has_module_linkage())
        linkage = "module";
    if (!*linkage)
        return done;
    Failed failed = context.ill_formed(
        id, "module.interface",
        "using declaration referring to '{}' with {} linkage cannot be "
        "exported",
        target.name(), linkage);
    context.note(target.where(), "target of using declaration");
    return failed;
}

Checked redeclared_in_module(Context &context, SyntaxElement id,
                             Declaration earlier)
{
    if ((!context.module_name() && !context.several_module_units()) ||
        !at_namespace_scope(context))
        return done;
    /* [module.unit]/7: a "replaceable global allocation or deallocation
       function" is attached to the global module wherever it is declared */
    if (auto function = earlier.as_function();
        function && function->is_replaceable_allocation())
        return done;
    /* [basic.link]/10: "If a declaration would redeclare a reachable
       declaration attached to a different module, the program is ill-formed"
       (clang's words) */
    const ModuleUnits &units = context.module_units();
    Optional<Name> mine, others;
    if (context.attaches_to_module())
        mine = units.module_of(units.current());
    if (earlier.is_attached_to_module())
        others = units.module_of(units.unit_of(earlier.index()));
    if (!(mine == others)) {
        Failed failed = Failed();
        if (mine && others)
            failed = context.ill_formed(id, "basic.link",
                                        "declaration of '{}' in module {} "
                                        "follows declaration in module {}",
                                        earlier.name(), *mine, *others);
        else if (mine)
            failed =
                context.ill_formed(id, "basic.link",
                                   "declaration of '{}' in module {} follows "
                                   "declaration in the global module",
                                   earlier.name(), *mine);
        else
            failed =
                context.ill_formed(id, "basic.link",
                                   "declaration of '{}' in the global module "
                                   "follows declaration in module {}",
                                   earlier.name(), *others);
        context.note(earlier.where(), "previous declaration is here");
        return failed;
    }
    /* [module.interface]/6: "A redeclaration of an exported declaration of
       an entity is implicitly exported.  An exported redeclaration of a
       non-exported declaration of an entity is ill-formed" */
    const char *linkage = "";
    if (earlier.has_internal_linkage())
        linkage = "internal";
    else if (earlier.has_module_linkage())
        linkage = "module";
    if (!context.exports() || !*linkage)
        return done;
    context.ill_formed(id, "module.interface",
                       "cannot export redeclaration '{}' here since the "
                       "previous declaration has {} linkage",
                       earlier.name(), linkage);
    context.note(earlier.where(), "previous declaration is here");
    return done;
}

/* ([impl.clang]: a namespace-definition that is exported may define the
   members of its classes) */
void member_not_exported(Context &context, SyntaxElement id)
{
    if (at_namespace_scope(context) &&
        context.exports_directly(declaring_region(context)))
        context.ill_formed(id, "module.interface",
                           "cannot export '{}' as it is not at namespace "
                           "scope",
                           context.name(id));
}

} // namespace cplusplus::sema2

} // extern "C++"
