// [basic.life]/7, [dcl.init.aggr]/7: a constexpr array named in its own
// initializer: the elements initialized before are read; one not
// initialized yet is outside its lifetime (no constant expression).
constexpr int selfref[2][2][2] = {1, selfref[0][0][0] + 1,
                                  1, selfref[0][1][0] + 1,
                                  1, selfref[0][1][1] + 1};
static_assert(selfref[1][0][1] == 3, "");
static_assert(selfref[1][1][1] == 0, "");
constexpr int flat[4] = {1, flat[0] + 1, flat[1] * 3};
static_assert(flat[2] == 6 && flat[3] == 0, "");

int main(int argc, char **)
{
    const int *p = flat + argc;
    if (p[1] != 6 || selfref[argc][0][1] != 3)
        return 1;
    return 0;
}
