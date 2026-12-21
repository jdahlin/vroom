/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [abi:mangling.expression]: a function template whose signature
   has a value-dependent template argument, encoded as clang does
   (X <expression> E): N+1, -N, N*2+1 */
template <int N> struct A {};
template <int N> int next(A<N + 1>) { return N; }
template <int N> int negated(A<-N>) { return N; }
template <int N> int odd(A<N * 2 + 1>) { return N; }

int main()
{
    int wrong = 0;
    wrong += next<2>(A<3>{}) != 2;
    wrong += negated<4>(A<-4>{}) != 4;
    wrong += odd<5>(A<11>{}) != 5;
    return wrong;
}
