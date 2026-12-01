// [expr.delete]/1: a class with cv-overloaded non-explicit conversion functions
// to the same pointer type (like std::atomic<T*>) converts via overload
// resolution when passed to delete.

struct Holder {
    int *p;
    operator int *() const { return p; }
    operator int *() const volatile { return p; }
};

int main() {
    Holder h{new int(42)};
    delete h;
    return 0;
}
