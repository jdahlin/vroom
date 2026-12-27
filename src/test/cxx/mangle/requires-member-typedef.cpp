/* [impl.clang] a member's requires-clause names the class's own typedefs as
   the types they are declared to be, in the class template's parameters
   (WTF::PtrHashBase<Ptr>::equal) */
namespace std
{
template <class T> struct add_const {
    using type = const T;
};
template <class T> using add_const_t = typename add_const<T>::type;
template <class A, class B> inline constexpr bool is_convertible_v = __is_convertible(A, B);
} // namespace std

template <class P> struct Ref {
    P *p;
};
template <class T> struct Pointee;
template <class T> struct Pointee<Ref<T>> {
    using type = T;
};
template <class T> struct Hash {
    typedef typename Pointee<T>::type Typedef;
    using Alias = typename Pointee<T>::type;
    // MANGLE: _ZN4HashI3RefIiEE16typedef_in_aliasERKS1_Qntsr3stdE16is_convertible_vIRKT_PNSt9add_constIN7PointeeIS5_E4typeEE4typeEE
    static int typedef_in_alias(const T &) requires(!std::is_convertible_v<const T &, std::add_const_t<Typedef> *>) { return 1; }
    // MANGLE: _ZN4HashI3RefIiEE14alias_in_aliasERKS1_Qntsr3stdE16is_convertible_vIRKT_PNSt9add_constIN7PointeeIS5_E4typeEE4typeEE
    static int alias_in_alias(const T &) requires(!std::is_convertible_v<const T &, std::add_const_t<Alias> *>) { return 1; }
    // MANGLE: _ZN4HashI3RefIiEE18pointer_to_typedefERKS1_Qntsr3stdE16is_convertible_vIRKT_PN7PointeeIS5_E4typeEE
    static int pointer_to_typedef(const T &) requires(!std::is_convertible_v<const T &, Typedef *>) { return 1; }
    // MANGLE: _ZN4HashI3RefIiEE16pointer_to_aliasERKS1_Qntsr3stdE16is_convertible_vIRKT_PN7PointeeIS5_E4typeEE
    static int pointer_to_alias(const T &) requires(!std::is_convertible_v<const T &, Alias *>) { return 1; }
    // MANGLE: _ZN4HashI3RefIiEE13typedef_aloneERKS1_Qntsr3stdE16is_convertible_vIRKT_N7PointeeIS5_E4typeEE
    static int typedef_alone(const T &) requires(!std::is_convertible_v<const T &, Typedef>) { return 1; }
    // MANGLE: _ZN4HashI3RefIiEE15template_memberIS1_EEiRKT_Qntsr3stdE16is_convertible_vIS6_PN7PointeeIS4_E4typeEE
    template <class X> static int template_member(const X &) requires(!std::is_convertible_v<const T &, Typedef *>) { return 1; }
};

int use(const Ref<int> &r)
{
    using H = Hash<Ref<int>>;
    return H::typedef_in_alias(r) + H::alias_in_alias(r) + H::pointer_to_typedef(r) + H::pointer_to_alias(r) + H::typedef_alone(r) + H::template_member(r);
}
