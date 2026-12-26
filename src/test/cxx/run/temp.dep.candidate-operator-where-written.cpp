/* cxx-run-flags: -std=c++20 */
/* [temp.dep.candidate]/1: "For the part of the lookup using unqualified name lookup, only function declarations from
   the template definition context are found": an operator visible only where the specialization is named is no
   candidate, in a signature, an alias, a class, a concept, a fold and a body */
template <class T> T &&declval();
struct Stream {
};
template <class T> struct Pointer {
    T *held;
    T *get() const { return held; }
};
namespace library
{
long operator<<(Stream &, const void *) { return 5; }
template <class T> auto signature(Stream &o, const Pointer<T> &p) -> decltype(o << p.get()) { return o << p.get(); }
template <class T> decltype(declval<Stream &>() << declval<T>()) explicit_argument(T t)
{
    Stream o;
    return o << t;
}
template <class T> struct Member {
    using type = decltype(declval<Stream &>() << declval<T>());
};
template <class T> using Alias = decltype(declval<Stream &>() << declval<T>());
template <class T>
concept Long = requires(Stream &o, T t) {
    requires sizeof(o << t) == sizeof(long);
};
template <class... T> decltype(auto) fold(Stream &o, T... t) { return (o << ... << t); }
template <class T> auto body(T t)
{
    Stream o;
    return o << t;
}
}
struct Unknown;
namespace user
{
char operator<<(Stream &, const void *) { return 1; }
Stream o;
Pointer<Unknown> p{};
Unknown *a = nullptr;
long total()
{
    static_assert(sizeof(library::signature(o, p)) == sizeof(long));
    static_assert(sizeof(library::explicit_argument(a)) == sizeof(long));
    static_assert(sizeof(library::Member<Unknown *>::type) == sizeof(long));
    static_assert(sizeof(library::Alias<Unknown *>) == sizeof(long));
    static_assert(library::Long<Unknown *>);
    static_assert(sizeof(library::fold(o, a)) == sizeof(long));
    return library::signature(o, p) + library::explicit_argument(a) + library::body(a) + library::fold(o, a) + (o << a);
}
}
int main()
{
    return user::total() != 21;
}
