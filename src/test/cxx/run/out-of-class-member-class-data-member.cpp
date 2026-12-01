// [temp.inst]/2: an out-of-class member class definition of a class template
// specialization is instantiated on demand when used as the type of a
// non-static data member of another out-of-class member class.

template <class T> struct Map {
    struct Node;
    struct Hash;
    Node *root = nullptr;
};

template <class T> struct Map<T>::Node {
    T value;
    Hash hash;
};

template <class T> struct Map<T>::Hash {
    int bits;
};

int main() {
    Map<int>::Node n{42, {7}};
    if (n.value != 42 || n.hash.bits != 7)
        return 1;
    return 0;
}
