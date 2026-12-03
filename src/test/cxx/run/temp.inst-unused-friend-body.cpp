// [temp.inst]/4, [temp.friend]: a friend function defined in a class
// template is instantiated only when it is used; its body being ill-formed
// for the arguments of a specialization that never compares (LLVM's
// DenseMapPair<K, V> and a V with no operator==) is no error and no
// refusal of the specialization.
template <typename K, typename V> struct Pair {
    K first;
    V second;
    friend bool operator==(const Pair &L, const Pair &R)
    {
        return L.first == R.first && L.second == R.second;
    }
    friend bool operator!=(const Pair &L, const Pair &R) { return !(L == R); }
};

struct NoEquality {
    int x;
};

struct WithEquality {
    int x;
    bool operator==(const WithEquality &o) const { return x == o.x; }
};

int main()
{
    Pair<int, NoEquality> a = {1, {2}};
    Pair<int, WithEquality> b = {1, {2}};
    Pair<int, WithEquality> c = {1, {3}};
    if (a.second.x != 2)
        return 1;
    if (!(b == b) || b == c || !(b != c))
        return 2;
    return 0;
}
