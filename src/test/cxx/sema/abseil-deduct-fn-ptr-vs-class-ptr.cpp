// Abseil absl/time/simulated_clock.cc: overload resolution where a
// function-pointer template parameter bool (*)(T*) is tried against a
// pointer-to-class argument (must fail deduction cleanly, not refuse).
// EXPECT: pass
template <typename T>
struct type_identity {
    using type = T;
};

struct Condition {
    template <typename T>
    Condition(bool (*)(T *), T *)
    {
    }
    template <typename T>
    Condition(T *, bool (type_identity<T>::type::*)())
    {
    }
};

struct WakeUpInfo {
    bool Ready() { return true; }
    Condition Make() { return Condition(this, &WakeUpInfo::Ready); }
};

int main()
{
    WakeUpInfo w;
    (void)w.Make();
    return 0;
}
