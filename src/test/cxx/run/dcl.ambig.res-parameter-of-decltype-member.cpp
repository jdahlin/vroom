/* [dcl.ambig.res]/1: g(G::type &x) declares a function when G::type is a
   type, which it is here through [dcl.type.decltype]/1: G is the type of a
   variable (Boost.Spirit X3's BOOST_SPIRIT_DECLARE). */
template <class Id, class Attribute> struct rule {
    using id = Id;
    using attribute_type = Attribute;
    static constexpr int count = 3;
};
template <class Id> struct rule_id {
};
struct plain {
    using type = int;
    static constexpr int count = 4;
};

extern const rule<struct grammar_id, int> grammar;
using grammar_type = decltype(grammar);
extern plain object;
typedef decltype(object) object_type;

template <class Iterator>
bool parse(rule_id<grammar_type::id>, Iterator &first,
           grammar_type::attribute_type &attribute);
int plus(object_type::type &x);
int unnamed(object_type::type);
int local_type(decltype(object) &);

/* a value of the class is the initializer still */
int product(grammar_type::count *object_type::count);

template <class Iterator>
bool parse(rule_id<grammar_type::id>, Iterator &first,
           grammar_type::attribute_type &attribute)
{
    attribute = *first++;
    return attribute == 7;
}
template bool parse<const int *>(rule_id<grammar_type::id>, const int *&,
                                 grammar_type::attribute_type &);
int plus(int &x)
{
    return ++x;
}
int unnamed(int x)
{
    return x * 2;
}

int main()
{
    /* the variable of an inner scope is the one found */
    struct inner {
        enum { type = 5 };
    } object;
    using inner_type = decltype(object);
    int initialized(inner_type::type);

    const int values[] = {7};
    const int *first = values;
    int attribute = 0;
    if (!parse(rule_id<grammar_id>(), first, attribute) || attribute != 7)
        return 1;
    if (plus(attribute) != 8 || unnamed(attribute) != 16)
        return 2;
    if (product != 12)
        return 3;
    return initialized == 5 ? 0 : 4;
}
