// [stmt.ranged]/1.3, [basic.lookup.argdep]: begin and end found by ADL as
// function templates, for a pointer to a class (BoringSSL's stacks)
extern "C" int printf(const char *, ...);
struct stack_a {
    int values[3];
};
template <typename S> struct iterator {
    const S *s;
    int i;
    int operator*() const { return s->values[i]; }
    iterator &operator++()
    {
        ++i;
        return *this;
    }
    bool operator!=(const iterator &o) const { return i != o.i; }
};
template <typename S> iterator<S> begin(const S *s) { return {s, 0}; }
template <typename S> iterator<S> end(const S *s) { return {s, 3}; }
int main()
{
    stack_a a = {{1, 2, 3}};
    stack_a *p = &a;
    int sum = 0;
    for (int v : p)
        sum = sum * 10 + v;
    printf("%d\n", sum);
    return sum != 123;
}
