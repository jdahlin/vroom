/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.param]/10: a parameter whose type an argument makes an array or a function is a pointer
template <class T, T t> int second() { return t[1]; }
int two[2] = {1, 2};
struct Three {
    using A = int[3];
    using F = int(int);
};
int three[3] = {1, 2, 4};
int twice(int i) { return i * 2; }
template <class C, typename C::A a> int last() { return a[2]; }
template <class C, typename C::F f> int call(int i) { return f(i); }

int main()
{
    if (second<int[2], two>() != 2)
        return 1;
    if (last<Three, three>() != 4)
        return 2;
    return call<Three, twice>(8) - 16;
}
