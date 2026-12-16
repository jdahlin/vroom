/*
 * entities.cpp: the entities of a translation unit and their declarations
 * (doc/PLAN-cxx-sema.md).
 *
 * [basic.pre]/5: "Every name that denotes an entity is introduced by a
 * declaration."  An entity has one record however often it is declared
 * ([basic.link]/1); each declaration is the syntax node that made it, in
 * the order they appeared.
 */
#include <array>
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

Entities::Entities()
{
    records.append(Entity());
    declarations.append(EntityDeclaration());
    slots.resize(64);
    for (Binding &slot : slots)
        slot = Binding();
}

namespace
{

uint32_t scope_hash(EntityIndex scope, uint32_t name)
{
    /* OPTIMIZATION: a multiplicative mix of the two words, its high bits */
    uint64_t key = (uint64_t{scope.index()} << 32 | name) * 0x9E3779B97F4A7C15u;
    return static_cast<uint32_t>(key >> 32 ^ key >> 13);
}

} // namespace

EntityIndex Entities::find(EntityIndex scope, uint32_t name) const
{
    if (name >= scopes_by_name.size() ||
        !(scopes_by_name[name] >> (scope.index() & 63) & 1))
        return {};
    size_t mask = slots.size() - 1;
    for (size_t i = scope_hash(scope, name) & mask; slots[i].entity;
         i = (i + 1) & mask)
        if (slots[i].scope == scope && slots[i].name == name)
            return slots[i].entity;
    return 0;
}

/* [dcl.link]/7: the first namespace-scope declaration of this C name. */
EntityIndex Entities::find_c_linkage(uint32_t name, Entity::Kind kind) const
{
    const StableArray<Entity, EntityIndex> &entries = records;
    size_t count = records.size();
    c_linkage_by_name.update(c_linkage,
                             [&](EntityIndex e) { return entries[e].name; });
    /* (the first made of them) */
    EntityIndex found = 0;
    for (uint32_t i = c_linkage_by_name.first(name); i;
         i = c_linkage_by_name.after(i)) {
        EntityIndex at = c_linkage[i - 1];
        const Entity &e = entries[at];
        if (at.index() < count && e.kind == kind &&
            (!e.enclosing ||
             entries[e.enclosing].kind == Entity::Kind::NamespaceEntity) &&
            (!found || at < found))
            found = at;
    }
    return found;
}

void Entities::give_c_linkage(EntityIndex e)
{
    if (records[e].c_language_linkage)
        return;
    records[e].c_language_linkage = true;
    c_linkage.append(e);
}

bool Entities::bound_by_using(EntityIndex scope, uint32_t name) const
{
    size_t mask = slots.size() - 1;
    for (size_t i = scope_hash(scope, name) & mask; slots[i].entity;
         i = (i + 1) & mask)
        if (slots[i].scope == scope && slots[i].name == name)
            return slots[i].by_using_declaration;
    return false;
}

bool Entities::bound_by_using_access(EntityIndex scope, uint32_t name,
                                     Access &access) const
{
    size_t mask = slots.size() - 1;
    for (size_t i = scope_hash(scope, name) & mask; slots[i].entity;
         i = (i + 1) & mask)
        if (slots[i].scope == scope && slots[i].name == name) {
            if (!slots[i].by_using_declaration)
                return false;
            access = slots[i].using_access;
            return true;
        }
    return false;
}

void Entities::grow()
{
    OwnedArray<Binding> old;
    old.resize(slots.size());
    for (size_t i = 0; i < slots.size(); i++)
        old[i] = slots[i];
    slots.resize(slots.size() * 2);
    for (Binding &slot : slots)
        slot = Binding();
    size_t mask = slots.size() - 1;
    for (const Binding &b : old) {
        if (!b.entity)
            continue;
        size_t i = scope_hash(b.scope, b.name) & mask;
        while (slots[i].entity)
            i = (i + 1) & mask;
        slots[i] = b;
    }
}

/* the entity e is what the name refers to in the scope from now on */
void Entities::bind(EntityIndex scope, uint32_t name, EntityIndex e,
                    bool by_using_declaration, Access using_access)
{
    size_t mask = slots.size() - 1;
    size_t i = scope_hash(scope, name) & mask;
    for (; slots[i].entity; i = (i + 1) & mask)
        if (slots[i].scope == scope && slots[i].name == name) {
            slots[i].entity = e;
            slots[i].by_using_declaration = by_using_declaration;
            slots[i].using_access = using_access;
            return;
        }
    if (name >= scopes_by_name.size()) {
        size_t old_size = scopes_by_name.size();
        scopes_by_name.resize(name + 1 + name / 2);
        for (size_t k = old_size; k < scopes_by_name.size(); k++)
            scopes_by_name[k] = 0;
    }
    scopes_by_name[name] |= uint64_t{1} << (scope.index() & 63);
    slots[i].scope = scope;
    slots[i].name = name;
    slots[i].entity = e;
    slots[i].by_using_declaration = by_using_declaration;
    slots[i].using_access = using_access;
    used++;
    if (used * 2 > slots.size())
        grow();
}

EntityIndex Entities::make(Entity::Kind kind, uint32_t name,
                           EntityIndex enclosing)
{
    Entity e;
    e.kind = kind;
    e.name = name;
    e.enclosing = enclosing;
    records.append(e);
    return EntityIndex{(records.size() - 1)};
}

void Entities::add_declaration(EntityIndex e, SyntaxRef node)
{
    EntityDeclaration d;
    d.node = node;
    auto index = declarations.size();
    declarations.append(d);
    Entity &record = records[e];
    if (record.last_declaration)
        declarations[record.last_declaration].next = index;
    else
        record.first_declaration = index;
    record.last_declaration = index;
    if (!record.enclosing ||
        records[record.enclosing].kind != Entity::Kind::ClassType)
        visible_changes++;
}

} // namespace cplusplus
