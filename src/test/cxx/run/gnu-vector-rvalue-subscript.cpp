/* [ext:gnu_vector_size] a lane of a vector rvalue is an xvalue to
   decltype ([dcl.type.decltype]/1), as clang has it; a reference bound to
   it is bound to a copy */
typedef int v4si __attribute__((vector_size(16)));
typedef int ext4 __attribute__((ext_vector_type(4)));
template <class T, class U> struct same {
    static constexpr bool value = false;
};
template <class T> struct same<T, T> {
    static constexpr bool value = true;
};

v4si g = {1, 2, 3, 4};
v4si make() { return g; }
const v4si make_const() { return g; }
ext4 make_ext() { return ext4{5, 6, 7, 8}; }
v4si &&expiring() { return static_cast<v4si &&>(g); }
const v4si &&const_expiring() { return static_cast<const v4si &&>(g); }

static_assert(same<decltype(make()[1]), int &&>::value);
static_assert(same<decltype((make()[1])), int &&>::value);
static_assert(same<decltype(make_const()[1]), int &&>::value);
static_assert(same<decltype(make_ext()[1]), int &&>::value);
static_assert(same<decltype((g + g)[1]), int &&>::value);
static_assert(same<decltype(expiring()[1]), int &&>::value);
static_assert(same<decltype(const_expiring()[1]), const int &&>::value);
static_assert(same<decltype(+make()[1]), int>::value);
static_assert(same<decltype(-make()[1]), int>::value);
static_assert(same<decltype((int)make()[1]), int>::value);
static_assert(same<decltype(g[1]), int &>::value);

int which(int &&) { return 1; }
int which(const int &) { return 2; }

int main()
{
    int &&r = make()[1];
    const int &c = make()[2];
    int v = expiring()[3];
    g[1] = 20;
    g[2] = 30;
    if (r != 2 || c != 3 || v != 4)
        return 1;
    if (which(make()[0]) != 1 || make_ext()[2] != 7)
        return 2;
    return 0;
}
