/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.dep.candidate]/1: a dependent call's unqualified lookup is
   the template definition context's: an overload declared after the
   template is not a candidate (f(int) after late, before early), while
   argument-dependent lookup adds the instantiation context's (N::h) */
int f(long) { return 1; }
template <class T> int late(T x) { return f(x); }
int f(int) { return 2; }
template <class T> int early(T x) { return f(x); }

namespace N {
struct S {};
} // namespace N
template <class T> int adl(T x) { return h(x); }
namespace N {
int h(S) { return 3; }
} // namespace N

int main()
{
    int wrong = 0;
    wrong += late(1) != 1;
    wrong += early(1) != 2;
    wrong += adl(N::S{}) != 3;
    return wrong;
}
