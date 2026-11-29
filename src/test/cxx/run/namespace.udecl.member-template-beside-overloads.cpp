/* [namespace.udecl]/14: a member template beside the functions a
   using-declaration brought: all the base's overloads stay visible */
struct converted {
    converted(const char *) {}
};
template <class T> struct handle {};
struct base {
    int pick(const char16_t *) { return 1; }
    int pick(converted) { return 2; }
    int pick(long) { return 3; }
};
struct factory : base {
    using base::pick;
    template <class T> int pick(handle<T>) { return 4; }
};

int main()
{
    factory f;
    if (f.pick("type") != 2)
        return 1;
    if (f.pick(u"type") != 1)
        return 2;
    if (f.pick(1L) != 3)
        return 3;
    if (f.pick(handle<int>()) != 4)
        return 4;
    return 0;
}
