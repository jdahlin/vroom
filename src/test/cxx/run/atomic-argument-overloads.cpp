/* [ext:clang_atomic] an atomic object as the argument of an overload set:
   its value's conversion sequence (clang's crash-GH170433.cpp) */
double f(double x) { return x; }
template <class = int> double f(double x) { return -x; }
int g(int x) { return x; }
template <class = int> int g(int x) { return -x; }
_Atomic double atomic_value = 42.5;
_Atomic int atomic_count = 3;
int main()
{
    if (f(atomic_value) != 42.5 || g(atomic_count) != 3)
        return 1;
    return 0;
}
