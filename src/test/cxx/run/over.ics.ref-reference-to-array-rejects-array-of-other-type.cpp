typedef unsigned long size_t;
typedef unsigned short uint16_t;
template <class T> struct Ref {
    const T *Data = nullptr;
    size_t Length = 0;
    Ref() = default;
    Ref(const T &OneElt) : Data(&OneElt), Length(1) {}
    Ref(const T *d, size_t n) : Data(d), Length(n) {}
    template <size_t N> Ref(const T (&Arr)[N]) : Data(Arr), Length(N) {}
};
static const uint16_t Table[][3] = {{1, 2, 3}, {4, 5, 6}};
static const uint16_t *find(unsigned op, unsigned dom, Ref<uint16_t[3]> t)
{
    for (size_t i = 0; i < t.Length; i++)
        if (t.Data[i][dom - 1] == op)
            return t.Data[i];
    return nullptr;
}
int main()
{
    const uint16_t *r = find(5, 2, Table);
    if (!r)
        return 1;
    return r[0] == 4 ? 0 : 2;
}
