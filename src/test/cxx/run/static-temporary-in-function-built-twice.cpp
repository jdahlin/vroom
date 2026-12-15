/* [stmt.dcl]/3: a function built a second time (the conditional temporaries'
   flags: a `&&` condition whose second operand makes temporaries with
   destructors) asked again for the objects of its static's initialization,
   and the builder made `_ZGR..._` twice: "invalid symbol redefinition"
   (OpenTTD's settings.cpp, IsConversionNeeded(ini, "gui", ...) with
   std::string parameters before a static constexpr initializer_list). */
namespace std {
template <class T> class initializer_list {
    const T *first;
    decltype(sizeof 0) count;
    constexpr initializer_list(const T *f, decltype(sizeof 0) n) : first(f), count(n) {}
public:
    constexpr initializer_list() : first(nullptr), count(0) {}
    constexpr const T *begin() const { return first; }
    constexpr const T *end() const { return first + count; }
};
} // namespace std

struct Str { Str(const char *s) : p(s) {} ~Str() { count++; } const char *p; static int count; };
int Str::count;
struct Item { const char *value; };
static bool need(const Str &a, const Str &b, const Item **out)
{
    static Item item = {"monthly"};
    *out = &item;
    return a.p[0] == b.p[0];
}
static int use(const char *v, std::initializer_list<const char *> l)
{
    int i = 0;
    for (const char *s : l) {
        if (s[0] == v[0])
            return i;
        i++;
    }
    return -1;
}
int load(int version)
{
    const Item *old_item;
    int result = 0;
    if (version < 5 && need("a", "a", &old_item)) {
        static constexpr std::initializer_list<const char *> names{"off", "monthly", "yearly"};
        result = use(old_item->value, names);
    }
    return result;
}
int main() { return load(1) == 1 && Str::count == 2 ? 0 : 1; }
