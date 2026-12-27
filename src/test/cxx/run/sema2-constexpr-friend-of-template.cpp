/* [dcl.constexpr]/7: a constexpr friend that a class template defines is a
   templated function: its return type may be no literal type.  Boost.LEAF's
   activate_context */
int active = 0;
template <class T> struct Context {
    class Deactivator {
        Deactivator(const Deactivator &) = delete;

    public:
        explicit constexpr Deactivator(Context &) { active++; }
        ~Deactivator() { active--; }
    };
    friend constexpr Deactivator activate(Context &context) noexcept
    {
        return Deactivator(context);
    }
};

int main()
{
    Context<int> context;
    {
        auto &&activated = activate(context);
        (void)activated;
        if (active != 1)
            return 1;
    }
    return active;
}
