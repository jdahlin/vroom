/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.names]/7, [temp.deduct]/8: a constrained alias template with
   dependent arguments in a signature: unsatisfied, deduction fails */
template<class T> concept Small = sizeof(T) <= 4;
template<Small T> using S = T;
template<class T> int f(S<T> *) { return 1; }
template<class T> int f(void *) { return 2; }
template<class T> S<T> g(T x) { return x; }
int g(...) { return 3; }
template<class T> struct W { template<class U = T> static int k(S<U> *) { return 6; }
                             template<class U = T> static int k(void *) { return 7; } };
struct Big { long a, b; };
int main() {
    int i = 0; Big b{};
    return !(f<int>(&i) == 1 && f<Big>(&b) == 2 && g(i) == 0 && g(b) == 3 &&
             W<int>::k(&i) == 6 && W<Big>::k(&b) == 7);
}
