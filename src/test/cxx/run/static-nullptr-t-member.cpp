/* [class.static.data]/4: a constexpr static data member of type
   std::nullptr_t with an in-class initializer (cppgc's
   kNoCppMarkingState) */
using nt = decltype(nullptr);

struct Local {
    static constexpr nt kNone = nullptr;
    explicit Local(int *p = kNone) : value(p) {}
    int *value;
};

static const void *address(const nt &n) { return &n; }

int main()
{
    Local a;
    if (a.value != nullptr)
        return 1;
    static_assert(Local::kNone == nullptr);
    if (!address(Local::kNone))
        return 2;
    return 0;
}
