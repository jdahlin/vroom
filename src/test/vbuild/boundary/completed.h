// Definitions made for this file ask of classes that the unit defines
template <class T>
concept Complete = requires { sizeof(T); };
template <class T> int whether()
{
    if constexpr (Complete<T>)
        return 1;
    else
        return 2;
}
struct Later;
inline int asks_size()
{
    return whether<Later>();
}
struct Base {
};
struct Derived;
int chosen(Base *);
int chosen(void *);
template <class T> int chooses(T *p)
{
    return chosen(p);
}
inline int asks_base(Derived *d)
{
    return chooses(d);
}
struct Friendly;
struct Related;
namespace beside
{
struct Parent {
};
int near(Parent *);
} // namespace beside
template <class T>
concept Nearby = requires(T *p) { near(p); };
template <class T> int is_near(T *)
{
    if constexpr (Nearby<T>)
        return 1;
    else
        return 2;
}
inline int asks_friend(Friendly *p)
{
    return is_near(p);
}
inline int asks_related(Related *p)
{
    return is_near(p);
}
