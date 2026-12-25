// [dcl.type.class.deduct]/1, [stmt.pre]: a placeholder for a deduced class
// type in a condition (WebKit's if (RefPtr p = weak.get()))
template <class T> struct ref {
    T *p;
    ref(T *q) : p(q) {}
    ref(const ref &o) : p(o.p) {}
    ~ref() { p = nullptr; }
    explicit operator bool() const { return p; }
    T *operator->() const { return p; }
};
struct item {
    int v;
    ref<item> next;
};

int first(item *i)
{
    if (ref r = i)
        return r->v;
    return 1;
}
int total(item *i)
{
    int sum = 0;
    while (const ref r{i}) {
        sum += r->v;
        i = r->next.p;
    }
    return sum;
}

int main()
{
    item b{3, nullptr}, a{4, &b};
    return first(&a) + first(nullptr) + total(&a) - 12;
}
