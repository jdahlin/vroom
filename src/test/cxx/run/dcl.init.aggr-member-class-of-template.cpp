/* [temp.dep.type]/9, [dcl.init.aggr]/5, /16: a list for an aggregate that is
   a member or local class of a template is made at instantiation: only then
   is it known how many clauses an array of N elements takes and how many
   elements are left (Qt's MetaObjectContents) */
template <int N> struct Contents {
    struct Data {
        int values[N];
        int after;
    } data = {}, some = {{1, 2}, 7}, elided = {1, 2, 3, 4};
};

constexpr Contents<3> constant;
static_assert(constant.data.values[2] == 0 && constant.data.after == 0);
static_assert(constant.some.values[1] == 2 && constant.some.values[2] == 0);
static_assert(constant.some.after == 7);
static_assert(constant.elided.values[2] == 3 && constant.elided.after == 4);

/* something else on the stack where the next call's objects are */
static void dirty()
{
    volatile int used[64];
    for (int i = 0; i < 64; i++)
        used[i] = -1;
}

template <int N> static int local()
{
    struct Data {
        int values[N];
        int after;
    } empty = {}, designated{.after = 7};
    Data array[] = {1, 2, 3, 4, 5};
    static_assert(sizeof array == 2 * sizeof(Data));
    int sum = 0;
    for (int i = 0; i < N; i++)
        sum += empty.values[i] + designated.values[i];
    return sum + empty.after + designated.after + array[0].after * 10 +
           array[1].values[0] * 100 + array[1].values[N - 1] + array[1].after;
}

template <int N> static int in_parentheses()
{
    struct Data {
        int values[N];
        int after;
    };
    return Data({1, 2}, 4).after + Data({1}).after + Data({1}, 5).values[2];
}

static int member()
{
    Contents<3> c;
    volatile int i = 2;
    return c.data.values[i] + c.some.values[i] + c.elided.values[i];
}

int main()
{
    dirty();
    if (local<3>() != 547)
        return 1;
    dirty();
    if (in_parentheses<3>() != 4)
        return 2;
    dirty();
    return member() == 3 ? 0 : 3;
}
