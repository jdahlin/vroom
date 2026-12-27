/* [temp.over.link]/5, [temp.names]/3: a template-parameter whose type ends in the first > of >> is the one written with "> =" */
template <bool B, class T = void> struct EI {}; template <class T> struct EI<true, T> { using type = T; }; template <bool B, class T = void> using et = typename EI<B, T>::type; template <class T> inline constexpr bool isp = false;
template <class P, class Q> using al = Q; template <class P, al<P, bool> = true> auto ta(P p); template <class P, al<P, bool>> auto ta(P p) { return p; } int main() { return ta(0); }
