/* [impl.gnu] the abi_tag of a class template is part of its name in a
   dependent specialization too, not only where its arguments are
   template-params */
template <class T> struct [[gnu::abi_tag("tg")]] Tagged {};
template <class T> struct Traits {
    typedef T type;
};
// MANGLE: _Z12of_parameterIiEvP6TaggedB2tgIT_E
template <class T> void of_parameter(Tagged<T> *) {}
// MANGLE: _Z9of_memberIiEvP6TaggedB2tgIN6TraitsIT_E4typeEE
template <class T> void of_member(Tagged<typename Traits<T>::type> *) {}
// MANGLE: _Z11of_decltypeIiEvP6TaggedB2tgIDTplcvT__ELi1EEE
template <class T> void of_decltype(Tagged<decltype(T() + 1)> *) {}
// MANGLE: _Z15of_pack_elementILi0EJicEEvP6TaggedB2tgI19__type_pack_elementIXT_EJDpT0_EEE
template <int N, class... T> void of_pack_element(Tagged<__type_pack_element<N, T...>> *) {}
template void of_parameter<int>(Tagged<int> *);
template void of_member<int>(Tagged<int> *);
template void of_decltype<int>(Tagged<int> *);
template void of_pack_element<0, int, char>(Tagged<int> *);

/* a template template-argument has no tags, in the name of a function or in
   its return type's */
template <template <class> class TT> struct Holder {};
// MANGLE: _Z12of_containerR6HolderI6TaggedE
void of_container(Holder<Tagged> &) {}
// MANGLE: _Z14make_containerv
Holder<Tagged> make_container() { return {}; }
// MANGLE: _Z10for_holderI6TaggedEvv
template <template <class> class TT> void for_holder() {}
template void for_holder<Tagged>();
