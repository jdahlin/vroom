/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.mem]/1: several template-heads before what is no member of a class
   template; what it would declare is reported once */
template <class> template <class T> constexpr bool variable = true;
template <class> template <class T> struct type {};
template <class> template <class T> void function(T);
template <class> template <class T> using alias = T;
template <class> template <class T> concept constraint = true;

template <class T> struct outer {
    template <class U> void member(U);
    template <class U> struct nested;
};
template <class T> template <class U> void outer<T>::member(U) {}
template <class T> template <class U> struct outer<T>::nested {};
outer<int>::nested<char> allowed;
