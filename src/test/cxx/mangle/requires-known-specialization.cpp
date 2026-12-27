/* [impl.clang] a variable template's template-id in a requires-clause none of
   whose arguments depends is the specialization's symbol, L _Z <encoding> E,
   its template's name a substitution candidate; a concept's stays as written,
   as does one that depends */
template <class T> constexpr bool ok = true;
template <class T> concept C = true;
namespace N
{
template <class T> constexpr bool on = true;
// MANGLE: _ZN1N28unqualified_in_its_namespaceIiEEiPT_QaaL_ZNS_2onIiEEE2onIS1_E
template <class T> int unqualified_in_its_namespace(T *) requires(on<int> && on<T>) { return 0; }
} // namespace N
template <class T> struct Holder {
    typedef int Int;
    // MANGLE: _ZN6HolderIiE5plainEPiQL_Z2okIiEE
    int plain(T *) requires(ok<int>) { return 0; }
    // MANGLE: _ZN6HolderIiE14member_typedefEPiQL_Z2okIiEE
    int member_typedef(T *) requires(ok<Int>) { return 0; }
    // MANGLE: _ZN6HolderIiE8repeatedEPiQaaaaaaL_Z2okIiEEL_ZS2_IcEE2okIT_EL_ZS2_IiEE
    int repeated(T *) requires(ok<int> && ok<char> && ok<T> && ok<int>) { return 0; }
    // MANGLE: _ZN6HolderIiE12concept_nameEPiQaa1CIiE1CIT_E
    int concept_name(T *) requires(C<int> && C<T>) { return 0; }
    // MANGLE: _ZN6HolderIiE12in_namespaceEPiQaaaaL_ZN1N2onIiEEEL_ZNS3_IcEEEsr1NE2onIT_E
    int in_namespace(T *) requires(N::on<int> && N::on<char> && N::on<T>) { return 0; }
};
int use(Holder<int> &h, int *p)
{
    return h.plain(p) + h.member_typedef(p) + h.repeated(p) + h.concept_name(p) + h.in_namespace(p) + N::unqualified_in_its_namespace(p);
}

/* [basic.lookup.unqual]/7: the class's own typedef before the namespace's */
typedef char Hidden;
template <class T> struct Traits {
    typedef int type;
};
template <class T> struct Hides {
    typedef typename Traits<T>::type Hidden;
    // MANGLE: _ZN5HidesIiE12member_firstEPiQ2okIPN6TraitsIT_E4typeEE
    int member_first(T *) requires(ok<Hidden *>) { return 0; }
};
int use(Hides<int> &h) { return h.member_first(nullptr); }
