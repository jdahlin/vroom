// [temp.explicit]/10: an explicit instantiation declaration of a class
// instantiates it, where it stands: what its definition asks of other classes
// is answered there.
template <class T> struct Later;
template <class T> constexpr bool defined_yet(...) { return false; }
template <class T, int = sizeof(Later<T>)> constexpr bool defined_yet(int)
{
    return true;
}
template <class T> struct Asks {
    static constexpr bool known = defined_yet<T>(0);
    int member[known ? 2 : 1];
};
extern template struct Asks<int>;
template <class T> struct Later {
    T value;
};
template struct Asks<int>;

int main() { return sizeof(Asks<int>) != sizeof(int); }
