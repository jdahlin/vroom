// [class.derived], [class.member.lookup]: the injected-class-name of a class
// that a base's template argument names by a qualified name (LLVM's
// AAPointerInfoImpl: StateWrapper<AA::PointerInfo::State, AAPointerInfo>
// calling State::begin()).
namespace AA {
namespace PI {
struct State {
    int begin() const { return 3; }
};
} // namespace PI
} // namespace AA

struct Base {
    virtual ~Base() {}
};

template <typename StateTy, typename BaseType, class... Ts>
struct Wrapper : public BaseType, public StateTy {
    using StateType = StateTy;
};

struct Impl : public Wrapper<AA::PI::State, Base> {
    int f() const { return State::begin(); }
};

int main()
{
    Impl i;
    if (i.f() != 3)
        return 1;
    return 0;
}
