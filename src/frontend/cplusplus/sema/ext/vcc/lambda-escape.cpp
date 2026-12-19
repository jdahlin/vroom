/*
 * lambda-escape.cpp: [impl.vcc] vcc's own style rule 15
 * (doc/RESEARCH-cxx-style.md): a lambda that captures by reference does not
 * outlive its scope.  -Wlambda-escape (off by default; cplusplus-check turns
 * it on for the front end's files).
 *
 * A closure type has no name and no assignment, and a captureless lambda alone
 * converts to a function pointer, so a closure leaves its scope only as a
 * template argument: these are the places a template can keep it.  A
 * diagnostic is issued for
 *
 *   field   a non-static data member of such a type (or a reference or a
 *           pointer to one) of a class that is no closure
 *   static  a variable of static or thread storage duration of such a type
 *   return  a function returning such a type
 *   new     a new-expression of such a type
 *   cast    a conversion to a pointer to void or to a character type of a
 *           pointer to one
 *
 * "such a type": a closure with a member of reference type (or an object
 * captured by reference), one that holds such a closure by value, and a class
 * derived from either (Overloaded).  Declarations in a system header are not
 * reported: its algorithm forwards the callable it was handed internally.
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

namespace
{

bool is_pointer_or_reference(const struct Type &t)
{
    return t.kind == Type::Kind::Pointer ||
           t.kind == Type::Kind::LvalueReference ||
           t.kind == Type::Kind::RvalueReference;
}

} // namespace

/* a closure that captures by reference: a member of reference type, or the
   member of an object captured by reference ([expr.prim.lambda.capture]/12) */
bool SemanticAnalysis::captures_by_reference(sema::Class c) const
{
    bool found = false;
    if (c.is_lambda())
        for (sema::Field field : c.data_members()) {
            Type::Kind kind = type_table[field.type().unqualified()].kind;
            found = found || kind == Type::Kind::LvalueReference ||
                    kind == Type::Kind::RvalueReference ||
                    entity_table[field.index()].captures_object;
        }
    return found;
}

bool SemanticAnalysis::keeps_reference_closure(sema::Class c) const
{
    bool found = captures_by_reference(c);
    if (c.is_lambda())
        for (sema::Field field : c.data_members()) {
            const struct Type &t = type_table[field.type().unqualified()];
            found = found || (t.kind == Type::Kind::ClassType &&
                              captures_by_reference(class_of(field.type())));
        }
    for (sema::Class base : c.base_classes())
        found = found || keeps_reference_closure(base);
    return found;
}

/* the type is such a closure, or a reference or pointer to one */
bool SemanticAnalysis::is_reference_closure_type(QualifiedType t) const
{
    const struct Type *r = &type_table[t.unqualified()];
    if (is_pointer_or_reference(*r))
        r = &type_table[r->operand.unqualified()];
    return r->kind == Type::Kind::ClassType &&
           keeps_reference_closure(class_of(r->entity));
}

void SemanticAnalysis::lambda_escapes(TokenIndex at, const char *how)
{
    (void)extension_used(DiagnosticId::SemaLambdaEscape, at, how);
}

/* the entities that keep a closure: members, statics and functions' returns,
   found when the unit is analysed (instantiations included) */
void SemanticAnalysis::report_lambda_escapes()
{
    for (uint32_t i = 1; i < entity_table.size(); i++) {
        const Optional<sema::Declared> entity = declared_numbered(i);
        if (!entity)
            continue;
        const Entity &x = entity_table[entity.value()];
        if (!x.first_declaration)
            continue;
        const char *how = "";
        if (x.kind == Entity::Kind::Variable && x.nonstatic_member) {
            if (!x.base_subobject &&
                !entity_table[x.enclosing].details().lambda &&
                is_reference_closure_type(x.type))
                how = "field";
        } else if (x.kind == Entity::Kind::Variable && !x.automatic &&
                   !variable_of(index_of(entity)).parameter() &&
                   is_reference_closure_type(x.type)) {
            how = "static";
        } else if (x.kind == Entity::Kind::Function && !x.implicit &&
                   !entity_table[x.enclosing].details().lambda &&
                   type_table[x.type.unqualified()].kind ==
                       Type::Kind::Function &&
                   is_reference_closure_type(
                       type_table[x.type.unqualified()].operand)) {
            how = "return";
        }
        if (!*how)
            continue;
        SyntaxElement n = entity_table.declaration(x.first_declaration).node;
        /* (a deduction guide returns a type that is no object's) */
        bool guide = n.is(SyntaxKind::DeductionGuide);
        if (n.is(SyntaxKind::TemplateDeclaration))
            for (SyntaxElement part : n.elements())
                guide = guide || part.is(SyntaxKind::DeductionGuide);
        if (guide)
            continue;
        lambda_escapes(n.first_token(), how);
    }
}

} // namespace cplusplus
