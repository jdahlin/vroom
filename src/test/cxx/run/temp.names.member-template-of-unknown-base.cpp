//% flags -frtti
/* [temp.names]/3, [class.member.lookup]: a member template of a base that a
   template computes, named without the keyword template, and a member type of
   one as typeid's operand (Boost.OpenMethod's registries, Boost.Signals2) */
namespace std {
class type_info {
  public:
    bool operator==(const type_info &other) const
    {
        return this == &other;
    }
};
} // namespace std

template <class T> struct Identity {
    using type = T;
};
template <class... Policies> struct Registry {
    template <class... Added>
    using with = typename Identity<Registry<Policies..., Added...>>::type;
    template <class Class> static int *pointer;
    template <class Class> static int number()
    {
        return sizeof...(Policies);
    }
    struct Handler {
        static int set(int value)
        {
            return value + 1;
        }
    };
};
template <class... Policies>
template <class Class>
int *Registry<Policies...>::pointer = nullptr;

struct First : Registry<int> {
};
struct Second : First::with<char> {
};
struct Third : Second {
};
struct Incomplete;

template <class T> struct Function {
    using first_argument_type = T;
};
template <class T> struct Signal : Function<T> {
};
using FirstSignal = Signal<First>;

int target;

int main()
{
    Second::pointer<Incomplete> = &target;
    if (Second::pointer<Incomplete> != &target)
        return 1;
    if ((First::pointer<Incomplete>))
        return 2;
    if (&Second::pointer<void> != &Third::pointer<void> ||
        &First::pointer<void> == &Second::pointer<void>)
        return 3;
    if (Third::number<Incomplete>() != 2)
        return 4;
    Second::Handler::set(target);
    if (Third::Handler::set(2) != 3)
        return 5;
    return sizeof(typeid(FirstSignal::first_argument_type)) !=
           sizeof(std::type_info);
}
