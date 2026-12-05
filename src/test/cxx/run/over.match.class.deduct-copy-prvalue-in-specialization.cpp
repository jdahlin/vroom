// [over.match.class.deduct]/1.3: in a member of a class template's
// specialization, ArrayRef x = f(); with f returning ArrayRef<int> deduces
// ArrayRef<int> from the copy deduction candidate (clang's TreeTransform.h).
template <typename T> struct ArrayRef {
    const T *data;
    int size;
    ArrayRef(const T *d, int n) : data(d), size(n) {}
};
static const int values[3] = {4, 5, 6};
ArrayRef<int> conditions() { return ArrayRef<int>(values, 3); }
template <typename D> struct Transform {
    int sum()
    {
        int total = 0;
        if (ArrayRef r = conditions(); r.size == 3)
            for (int i = 0; i < r.size; i++)
                total += r.data[i];
        ArrayRef s = conditions();
        return total + s.size;
    }
};
int main()
{
    Transform<long> t;
    return t.sum() == 18 ? 0 : 1;
}
