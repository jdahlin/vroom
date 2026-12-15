// [abi:expressions] typename P<T>::type(0) in a fold over an alias template's pack: the qualifier once per element, as libstdc++'s __promoted_t (std::fmod)
template <class T> struct I { enum { value = 0 }; };
template <class T, bool = I<T>::value> struct P { typedef double type; };
template <class... T> using PT = decltype((typename P<T>::type(0) + ...));
template <class T, class U> using P2 = P<PT<T, U>>;
template <class T, class U> typename P2<T, U>::type f(T x, U) { return x; }
int main() { return (int)f(1, 2); }

// MANGLE: _Z1fIiiEN1PIDTplcvNS0_IT_Xsr1IIS1_EE5valueEE4typeELi0EcvNS0_IT0_Xsr1IIS4_EE5valueEE4typeELi0EEXsr1IIS7_EE5valueEE4typeES1_S4_
