/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.arg.nontype]/2: a converted constant expression of the
   parameter's type: 255 as unsigned char, -1 as long, a char as int */
template <unsigned char N> int f() { return N; }
template <long N = -1> long h() { return N; }
template <int N> struct A {
    static int get() { return N; }
};

int main()
{
    int wrong = 0;
    wrong += f<255>() != 255;
    wrong += h() != -1;
    wrong += A<'a'>::get() != 97;
    return wrong;
}
