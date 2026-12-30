/* [class.mfct.non-static]/3: a member called in the requires-clause or the
   trailing return type of a generic lambda is one of the enclosing object */
// std: c++20
struct H {
    int n = 1;
    int member(int i)
    {
        return n += i;
    }
    int call()
    {
        auto a = [this](const auto &v)
            requires requires { member(v); }
        { return member(v); };
        auto b = [this](const auto &v) -> decltype(member(v)) {
            return member(v);
        };
        auto c = [this]() {
            return [this](const auto &v)
                requires requires { member(v); }
            { return member(v); }(3);
        };
        return a(1) + b(2) + c();
    }
};
int main()
{
    H h;
    return h.call() != 2 + 4 + 7;
}
