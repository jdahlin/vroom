/* cxx-run-flags: -std=c++20 */
/* [over.built]/18, [expr.prim.lambda.closure]/9: a captureless lambda, a generic one too, converts to the function
   pointer it is compared with */
static auto generic = [](auto *) {};
static auto exact = [](int *) {};
static void other(int *) {}
struct Null {
    template <class T> operator T *() const { return nullptr; }
};
int main()
{
    void (*p)(int *) = generic;
    void (*q)(int *) = exact;
    int n = 0;
    int *at = &n;
    if (!(p == generic) || generic != p || p == exact || !(exact == q))
        return 1;
    p = other;
    return p == generic || at == Null();
}
