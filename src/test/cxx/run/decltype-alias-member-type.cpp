// A qualified member type of an alias to decltype(expr) in a type-id
// (with cv-qualifiers or pointer) and in a cv-qualified block declaration.

struct Map {
    struct Entry {
        int key;
        int value;
    };
    Entry items[2];
};

template <class T> struct Box {
    T ptr;
    int read() const { return ptr->value; }
};

struct Holder {
    Map map;
    int run() {
        using DepsMap = decltype(map);
        Box<const DepsMap::Entry *> box{&map.items[1]};
        Box<DepsMap::Entry *> mut_box{&map.items[0]};
        const DepsMap::Entry *e = box.ptr;
        return e->value + mut_box.read();
    }
};

int main() {
    Holder h{{{{1, 10}, {2, 32}}}};
    return h.run() == 42 ? 0 : 1;
}
