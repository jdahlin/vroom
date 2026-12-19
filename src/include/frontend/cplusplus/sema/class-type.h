/*
 * sema/class-type.h: the type sema::Class, ahead of SemanticAnalysis so that
 * its state can hold one.  sema.h includes it; the inline bodies, which need
 * the whole analysis, are in sema/class.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_CLASS_TYPE_H

#include "frontend/cplusplus/sema/declared-type.h"

namespace cplusplus::sema
{

/* the stepping rules of Class::direct_subobjects */
struct SubobjectSteps {
    using Source = SemanticAnalysis;
    struct Position {
        EntityIndex c;
        /* among the bases, then (from bases on) among the members */
        uint32_t at = 0, bases = 0;
        bool operator==(const Position &other) const
        {
            return at == other.at;
        }
    };
    static EntityIndex entity_at(const Source &s, Position p);
    static Field value(const Source &s, Position p);
    static Position step(const Source &s, Position p)
    {
        p.at++;
        return first_from(s, p);
    }
    /* p, or the next position that is no repeated base or unnamed
       bit-field */
    static Position first_from(const Source &s, Position p);
};
/* a part of a table, some of whose entries are passed over */
struct FilteredPosition {
    uint32_t at = 0, end = 0;
    bool operator==(const FilteredPosition &other) const
    {
        return at == other.at;
    }
};
/* those of Class::data_members: class_members but the base subobjects */
/* a class's constructor chain */
struct ConstructorSteps {
    using Source = SemanticAnalysis;
    using Position = EntityIndex;
    static Function value(const Source &s, Position at);
    static Position step(const Source &s, Position at);
};

/* those of Class::members: class_members, the base
   subobjects among them */
struct MemberSteps : RunSteps {
    using Source = SemanticAnalysis;
    static Field value(const Source &s, Position p);
    static Position step(const Source &, Position p)
    {
        return p + 1;
    }
};

struct DataMemberSteps {
    using Source = SemanticAnalysis;
    using Position = FilteredPosition;
    static Field value(const Source &s, Position p);
    static Position step(const Source &s, Position p)
    {
        return first_from(s, {.at = p.at + 1, .end = p.end});
    }
    static Position first_from(const Source &s, Position p);
};
/* those of Class::base_classes and virtual_base_classes: the class of each
   base-specifier that names one (an erroneous one may not) */
struct BaseClassSteps {
    using Source = SemanticAnalysis;
    struct Position : FilteredPosition {
        bool virtual_bases = false;
    };
    static Class value(const Source &s, Position p);
    static Position step(const Source &s, Position p)
    {
        p.at++;
        return first_from(s, p);
    }
    static Position first_from(const Source &s, Position p);
    static EntityIndex class_at(const Source &s, Position p);
};
/*
 * [class.derived]: one base class subobject of a class, as its
 * base-specifier declared it (a virtual base once, [class.mi]/4).  A base is
 * an entity wherever one is taken.
 */
class Base
{
  public:
    Base(Indexed, EntityIndex specifier) : id(specifier)
    {
    }
    friend bool operator==(Base a, Base b)
    {
        return a.id == b.id;
    }
    operator EntityIndex() const
    {
        return id;
    }
    /* the number of its entity, for a node's raw operand */
    uint32_t number() const
    {
        return id.index();
    }
    /* its class; a dependent base names none to ask for */
    Class cls() const;
    bool is_virtual() const;
    bool dependent() const;
    Access access() const;
    QualifiedType type() const;

  private:
    const Entity &entity() const;
    EntityIndex id;
};
struct BaseSteps {
    using Source = SemanticAnalysis;
    using Position = uint32_t;
    static Base value(const Source &s, Position p);
    static Position step(const Source &, Position p)
    {
        return p + 1;
    }
};
struct VirtualBaseSteps {
    using Source = SemanticAnalysis;
    using Position = uint32_t;
    static Base value(const Source &s, Position p);
    static Position step(const Source &, Position p)
    {
        return p + 1;
    }
};
using Bases = EntityRange<BaseSteps>;
using VirtualBases = EntityRange<VirtualBaseSteps>;

using DirectSubobjects = EntityRange<SubobjectSteps>;
using DataMembers = EntityRange<DataMemberSteps>;
using Constructors = EntityRange<ConstructorSteps>;
using BaseClasses = EntityRange<BaseClassSteps>;

/*
 * [class]: one class, as the analysis sees it: a checked handle of the
 * context and the entity (small, passed by value; records store the
 * EntityIndex).  It answers what class code asks of a class and walks its
 * bases and members, so that code filters no class_members and unwraps no
 * base-specifier.  Only SemanticAnalysis::as_class and class_of make one, and
 * both check the entity's kind, so a function taking a Class checks nothing.
 */
class Class : public Declared
{
  public:
    Class() = default;
    friend bool operator==(Class a, Class b)
    {
        return a.id == b.id;
    }
    Entity::Linkage linkage_of_name() const;
    /* [temp.spec]: it was instantiated from a template */
    bool instantiated() const;
    bool is_lambda() const;
    /* the virtual table and layout facts of a dynamic class, else none */
    Optional<const DynamicClass &> dynamic_record() const;
    /* false for one given up after an error */
    bool declared() const;
    /* this class, none for one given up after an error */
    Optional<Class> if_declared() const;
    /* [class.mem]/6: defined, with its size known */
    bool complete() const;
    uint64_t byte_size() const;
    bool is_union() const;
    /* [abi:definitions] dynamic class: it has a virtual function or a
       virtual base, so a virtual table pointer */
    bool dynamic() const;
    bool has_virtual_bases() const;
    /* the class of an anonymous union or struct */
    bool is_anonymous() const;
    /* [class.dtor]: its declared destructor */
    bool destructor_is_deleted() const;
    bool destructor_is_user_provided() const;
    bool aggregate() const;
    /* a constructor entity or a constructor template */
    bool has_constructors() const;
    /* default-initializing an object of it calls no constructor: its
       default constructor is trivial and can be used anywhere */
    bool constructs_nothing() const;
    /* [class.temporary]/3: a copy or move constructor not deleted, each of
       those trivial, and a trivial destructor: an object of it is passed as
       its bytes and destroyed by nothing */
    bool trivial() const;
    /* none while it has none declared, implicitly or not */
    Optional<Function> destructor() const;
    Constructors constructors() const;

    /* [class.prop]/2: no non-static data member but bit-fields of size zero,
       no virtual function or base, every base empty; not a union */
    bool empty() const;
    /* [class.virtual]/1: it declares or inherits a virtual function (a
       virtual base alone does not make it so) */
    bool polymorphic() const;
    /* [class.dtor]/9: its destructor, or that of a base, is virtual */
    bool has_virtual_destructor() const;
    /* [class.derived]/2: whether base is a direct or indirect base class of
       it, virtual ones included */
    bool derives_from(Class base) const;

    /* its non-static data members in declaration order, without the base
       subobjects class_members lists among them; with the unnamed
       bit-fields, which have a place in it but are no members
       ([class.bit]/2) */
    DataMembers data_members() const;
    /* its direct base classes, virtual ones too, in the order written */
    BaseClasses base_classes() const;
    /* [class.mi]/4: every virtual base class, direct or not, once */
    BaseClasses virtual_base_classes() const;
    /* the base class subobjects themselves: their access, offset and whether
       they are virtual */
    Bases bases() const;
    VirtualBases virtual_bases() const;
    /* [intro.object]/2: the direct base class subobjects, then the
       non-static data members, in declaration order.  A base with storage
       is among the members too and comes once; an unnamed bit-field is no
       member ([class.bit]/2). */
    DirectSubobjects direct_subobjects() const;
    /* everything laid out in it: the non-static data members and, where they
       are, the base subobjects with storage */
    MemberRun members() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend struct BaseClassSteps;

  public:
    /* [basic.scope.class]: a class is a scope */
    operator Scope() const;
    /* [basic.scope]: the scope it introduces */
    Scope scope() const;

  private:
  protected:
    using Declared::Declared;

  private:
};

} // namespace cplusplus::sema

#endif
