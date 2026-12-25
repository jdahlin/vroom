/* [temp.deduct]/8, [temp.constr.atomic]/3: access is part of the answer of a partial specialization's
   match, a concept or a deduction asked in a base-specifier, whose own names' access is checked later. */
class It { using value_type=int; public: using pub = int; };
template<class...> using V=void;
template<class T, class=void> struct tr { static constexpr bool v=false; }; template<class T> struct tr<T,V<typename T::value_type>> { static constexpr bool v=true; };
template<class T> int s(typename T::value_type*); template<class T> char s(...);
template<class T> concept Spec = requires { typename T::value_type; };
template<bool,int> struct R {}; template<int N> struct R<false,N>{ static constexpr int ok=N; };
template<class T> struct B1 : R<tr<T>::v,1> {};
template<class T> struct B2 : R<sizeof(s<T>(0))!=1,2> {};
template<class T> struct B3 : R<Spec<T>,3> {};
template<class T, class U=T> requires (!Spec<T>) struct Q{ static constexpr bool v=false;}; template<class T> struct B4 : R<Q<T>::v,4> {};
template<class T> int c(T) requires Spec<T>; template<class T> char c(...);
template<class T> struct B5 : R<sizeof(c<T>(T()))!=1,5> {};
static_assert(B1<It>::ok+B2<It>::ok+B3<It>::ok+B4<It>::ok+B5<It>::ok==15);
struct D1 : R<tr<It>::v,1> {}; struct D2 : R<sizeof(s<It>(0))!=1,2> {}; struct D3 : R<Spec<It>,3>{}; struct D5 : R<sizeof(c<It>(It()))!=1,5>{};
static_assert(D1::ok+D2::ok+D3::ok+D5::ok==11);
class Own { using value_type=int; template<class T> static int m(typename T::value_type*); template<class T> static char m(...); struct In : R<sizeof(m<Own>(0))!=4,6> {}; friend int own(); };
int own() { return Own::In::ok; }
int main() { return own() - 6; }
