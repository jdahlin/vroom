/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/3: a friend a class template first declares, whose types name members of the class: each specialization's */
template <class S, class T> struct SlotBase {
    T *address;
    friend S operator+(int i, const S &s)
    {
        S moved = s;
        moved.address += i;
        return moved;
    }
};
template <class T> struct Slot : SlotBase<Slot<T>, T> {
    class Reference {
      public:
        T *p;
        void swap(Reference &o)
        {
            T t = *p;
            *p = *o.p;
            *o.p = t;
        }
    };
    using reference = Reference;
    enum Kind { plain, weak };
    Reference operator*() const { return {this->address}; }
    friend void swap(Reference a, Reference b) { a.swap(b); }
    friend int read(const reference &r, Kind k) { return static_cast<int>(*r.p) + k; }
    friend int operator-(Slot a, Slot b) { return static_cast<int>(a.address - b.address); }
};
template <class T> int swapped()
{
    T values[2] = {1, 2};
    Slot<T> a, b;
    a.address = values;
    b = 1 + a;
    swap(*a, *b);
    return values[0] * 10 + values[1] + (b - a) + read(*a, Slot<T>::weak);
}
int main() { return !(swapped<int>() == 25 && swapped<long>() == 25 && swapped<unsigned char>() == 25); }
