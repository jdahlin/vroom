/* cxx-run-flags: -std=c++20 -fexceptions */
/* cxx-run-requires: os!=windows */
/* [class.copy.elision]/3: a structured binding is no variable of automatic storage duration but a name of
   part of an object, which may live on: returned and thrown it is copied, never moved from */
struct Moved {
    int v = 0;
    Moved(int i) : v(i) {}
    Moved(const Moved &o) : v(o.v) {}
    Moved(Moved &&o) : v(o.v) { o.v = -1; }
};
struct Entry {
    Moved key, value;
};
static Entry entries[2] = {{1, 10}, {2, 20}};

Moved find(int key)
{
    for (auto &[k, v] : entries)
        if (k.v == key)
            return v;
    return 0;
}
Moved first()
{
    auto &[k, v] = entries[0];
    return k;
}
Moved of_copy(int &left)
{
    auto [k, v] = entries[1];
    struct Look {
        int &left;
        const Moved &at;
        ~Look() { left = at.v; }
    } look{left, k};
    return k;
}
void thrown()
{
    auto &[k, v] = entries[1];
    throw v;
}
template <class T> T in_template(T (&array)[2])
{
    auto &[a, b] = array;
    return b;
}

int main()
{
    if (find(2).v != 20 || find(2).v != 20)
        return 1;
    if (first().v != 1 || first().v != 1)
        return 2;
    int left = 0;
    if (of_copy(left).v != 2 || left != 2)
        return 3;
    try {
        thrown();
    } catch (Moved &m) {
        if (m.v != 20)
            return 4;
    }
    if (entries[1].value.v != 20)
        return 5;
    Moved array[2] = {3, 4};
    if (in_template(array).v != 4 || array[1].v != 4)
        return 6;
    /* (a variable is moved from) */
    Moved variable(7);
    auto moves = [](Moved m) { return m; };
    return moves(variable).v - 7;
}
