/* cxx-run-flags: -std=c++20 */
/* [ext:clang] __PRETTY_FUNCTION__ in a generic lambda's call operator with a
   trailing-return-type: the return type is printed as auto */
constexpr bool same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}
struct Unique {};
struct Symbol {
    int decode(int *p) const
    {
        auto create = [&](auto buffer) -> Unique * {
            if (same(__PRETTY_FUNCTION__,
                     "auto Symbol::decode(int *)::(lambda)::operator()("
                     "auto) const [buffer:auto = int *]"))
                return nullptr;
            return reinterpret_cast<Unique *>(buffer);
        };
        return create(p) != nullptr;
    }
};
int main()
{
    int x = 0;
    return Symbol{}.decode(&x);
}
