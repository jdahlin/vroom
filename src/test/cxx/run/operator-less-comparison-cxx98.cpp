/* cxx-run-flags: -std=c++98 */
/* before C++20 an operator-function-id followed by < is a template-id
   only when it names a template ([temp.names]/2): operator- < (...) is a
   comparison of two function pointers */
struct S {
    int v;
};
void operator-(S, S) {}
template<typename T> void operator+(T, T) {}
int main()
{
    bool b = (void (*)(S, S))operator- < (void (*)(S, S))operator-;
    if (b)
        return 1;
    S x = {1};
    operator+<S>(x, x);
    return 0;
}
