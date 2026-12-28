/*
 * abstract-classes.cpp: [class.abstract] Abstract classes, see
 * abstract-classes.h.
 */
module;

module cplusplus;

import :internal;
import :rules_class;

extern "C++" {

namespace cplusplus::sema2
{

Optional<Class> abstract_class(Type type)
{
    type = type.element_type();
    auto c = type.as_class();
    if (!c || type.is_dependent() || !c->is_abstract() || !type.is_complete())
        return none_value;
    return c;
}

Checked not_abstract(Context &context, Location at, Type type, AbstractUse use)
{
    auto c = abstract_class(type);
    if (!c)
        return done;
    Type of = Type::of_class(*c);
    /* (an array is refused for its elements) */
    if (type.as_array())
        use = AbstractUse::ArrayElement;
    switch (use) {
    case AbstractUse::ArrayElement:
        break;
    case AbstractUse::DataMember:
        return context.ill_formed(at, "class.abstract",
                                  "field type '{}' is an abstract class", of);
    case AbstractUse::Parameter:
        return context.ill_formed(at, "class.abstract",
                                  "parameter type '{}' is an abstract class",
                                  of);
    case AbstractUse::Return:
        return context.ill_formed(at, "class.abstract",
                                  "return type '{}' is an abstract class", of);
    case AbstractUse::Variable:
        return context.ill_formed(at, "class.abstract",
                                  "variable type '{}' is an abstract class",
                                  of);
    }
    return context.ill_formed(at, "class.abstract",
                              "array of abstract class type '{}'", of);
}

} // namespace cplusplus::sema2

} // extern "C++"
