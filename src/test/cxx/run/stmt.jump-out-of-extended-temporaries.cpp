// [stmt.jump]/2, [class.temporary]/6: a temporary whose lifetime a reference
// extends is destroyed once by return, break, continue and goto; beside an
// array of variable length
int alive, made;
struct T {
    int v;
    T(int v) : v(v)
    {
        alive++;
        made++;
    }
    ~T() { alive--; }
};
struct Range {
    T t;
    int data[4];
    const int *begin() const { return data; }
    const int *end() const { return data + 4; }
};
struct Holder {
    const T &r;
    int more;
};
int first_even(int from)
{
    for (int v : Range{T(1), {from, from + 1, from + 2, from + 3}}) {
        const T &inner = T(v);
        if (inner.v % 2)
            continue;
        return inner.v + alive * 100;
    }
    return -1;
}
int leave(int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        Holder h{T(i), i};
        char room[i + 1];
        room[i] = 1;
        for (int v : Range{T(2), {1, 2, 3, 4}}) {
            if (v == 2)
                continue;
            if (v == 4)
                break;
            if (i == 3)
                goto out;
            sum += v * h.r.v + room[i];
        }
    }
out:
    return sum;
}
template <class X> int seconds(const X &rows)
{
    int sum = 0;
    for (const auto &[a, b] : rows)
        if (const T &t = T(b); a != 3)
            sum += t.v;
    return sum;
}
int main()
{
    if (first_even(5) != 206 || alive)
        return 1;
    if (made != 3)
        return 2;
    if (leave(5) != 18 || alive)
        return 3;
    int rows[3][2] = {{1, 2}, {3, 4}, {5, 6}};
    if (seconds(rows) != 8 || alive)
        return 4;
    return 0;
}
