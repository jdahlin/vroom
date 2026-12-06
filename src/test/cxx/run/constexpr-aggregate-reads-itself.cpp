// A constexpr aggregate whose initializer list reads its own earlier
// member: the object being initialized (clang's constant-expression-cxx14.cpp
// modify_temporary_during_construction does so through a reference member).
struct P {
    int first;
    int second;
};
constexpr P p = {3, p.first * 2};
static_assert(p.second == 6, "");

int main()
{
    if (p.second != 6)
        return 1;
    return 0;
}
