/* [impl.clang] __type_pack_element of a dependent index keeps the builtin
   template's name, its types one argument pack, the name a substitution
   candidate (WebKit's Variant: base<Ts...>::get_alt) */
template <unsigned long I, class T> struct alt {
    T v;
};
template <unsigned long I, class... T> using element_t = __type_pack_element<I, T...>;

template <class... Ts> struct base {
    template <unsigned long I> using alt_at = alt<I, element_t<I, Ts...>>;
    // MANGLE: _ZNKR4baseIJicEE3getILm1EEERK3altIXT_E19__type_pack_elementIXT_EJicEEEv
    template <unsigned long I> const alt_at<I> &get() const & { return *static_cast<const alt_at<I> *>(p); }
    void *p;
};

// MANGLE: _Z4ownsILm0EJcsEE19__type_pack_elementIXT_EJDpT0_EEv
template <unsigned long I, class... T> __type_pack_element<I, T...> owns() { return {}; }

// MANGLE: _Z4bothILm0EJcsEE3altIXT_E19__type_pack_elementIXT_EJDpT0_EEEPS4_
template <unsigned long I, class... T>
alt<I, __type_pack_element<I, T...>> both(__type_pack_element<I, T...> *) { return {}; }

int use(const base<int, char> &b, char *c)
{
    return b.get<1>().v + owns<0, char, short>() + both<0, char, short>(c).v;
}

/* the builtin's template-id closed by >> is the one closed by > */
template <class T, T... I> struct sequence {};
// MANGLE: _Z6lengthIiLi0EEv3altILm0E18__make_integer_seqI8sequenceiXT0_EEEPS3_T_
template <class T, int I>
void length(alt<0, __make_integer_seq<sequence, int, I>>, __make_integer_seq<sequence, int, I> *, T) {}
void use_length() { length<int, 0>({}, nullptr, 1); }

/* the index a template around it gave is a std::size_t */
template <class...> struct list {};
template <int N, class... T> struct outer {
    // MANGLE: _ZN5outerILi0EJiEE5innerIJiEEEv4listIJDpT_EEP19__type_pack_elementILm0EJS4_EE
    template <class... U> void inner(list<U...>, __type_pack_element<N, U...> *) {}
};
void use_inner() { outer<0, int>().inner<int>({}, static_cast<int *>(nullptr)); }
