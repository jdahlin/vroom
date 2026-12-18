/*
 * sema/node-type.h: sema::Node, what every handle is, ahead of Entity, whose
 * enclosing scope is a handle.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_NODE_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_NODE_TYPE_H

namespace cplusplus
{
struct Entity;
class Entities;
} // namespace cplusplus

namespace cplusplus::sema
{

class Class;
class Declared;
class Scope;

/* what every handle is: one entity of the analysis's table */
/* how a handle is made from its entity's index */
struct Indexed {};
inline constexpr Indexed indexed{};

class Node
{
  public:
    Node() = default;
    EntityIndex index() const
    {
        return id;
    }
    operator EntityIndex() const
    {
        return id;
    }

  protected:
    Node(Indexed, EntityIndex entity_index) : id(entity_index)
    {
    }
    const Entity &entity() const;
    EntityIndex id;
};

} // namespace cplusplus::sema

#endif
