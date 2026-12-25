/* [temp.dep.type] and [abi:expressions]: the dependent braced cast in
   the return type keeps the cv-qualification of the qualified alias. */
namespace N {
template<class T> struct W {};
template<class T> using A = const W<T>;
}

template<class T> auto f(T) -> decltype(N::W<T>{}) { return {}; }
template<class T> auto g(T) -> decltype(N::A<T>{}) { return {}; }

int main()
{
    f(1);
    g(1);
}
