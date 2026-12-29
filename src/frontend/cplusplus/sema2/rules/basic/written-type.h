/*
 * written-type.h: [impl.clang] a type as the program wrote it, for a
 * diagnostic: 'PT' (aka 'std::packaged_task<int ()>'), 'ex::nonesuch'.  It is
 * read from the tokens when an error needs it: nothing is kept for it.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* where the type of a non-type template parameter is written */
struct StructuralPlace {
    enum class How : uint8_t {
        Declared,
        /* ... with a placeholder, `argument` being of the type */
        Placeholder,
        /* ... for a deduced class type, of which `argument` is */
        Deduced,
        /* ... naming earlier parameters, whose arguments are in it */
        Substituted
    };
    How how = How::Declared;
    /* the parameter's declarator-id */
    Optional<Location> id;
    Optional<Location> argument;
};

class WrittenType
{
  public:
    /* the class `c` of the object being initialized (Context::initialized),
       else as types are named */
    WrittenType(Context &context, Class c);
    /* `type`, of a non-type template parameter */
    WrittenType(Context &context, Type type, StructuralPlace place);
    /* in quotes: 'PT' (aka 'N::P<int>') */
    const char *text() const
    {
        return out.text();
    }

    /* the template-argument-list written after the template-name at `name`,
       with the arguments of `made`, the specialization it is in, into `out`;
       false when it names what is no parameter of it */
    static bool arguments_within(const Context &context, Location name,
                                 Specialization made, DiagnosticText &out);

  private:
    void quote(const DiagnosticText &canonical, const DiagnosticText &written,
               bool known);
    DiagnosticText out;
};

} // namespace cplusplus::sema2
