// [stmt.dcl]/4: the static locals of a function with internal linkage whose every call is inlined (always_inline) keep
// their initial values: Skia's tables of lane numbers read as zeros, though the code using them was right.

#define INLINE __attribute__((always_inline)) static inline

INLINE int table(int i) {
    static constexpr unsigned values[] = {5, 6, 7};
    return values[i];
}

INLINE const char *text() {
    static const char value[] = "xyz";
    return value;
}

INLINE int &counter() {
    static int count = 40;
    return count;
}

struct Object {
    int value;
    explicit Object(int v) : value(v) {}
    ~Object() {}
};
INLINE Object &guarded(int v) {
    static Object object(v);
    return object;
}

// one inlined into another
INLINE int inner(int i) {
    static const int values[] = {1, 2, 3};
    return values[i];
}
INLINE int outer(int i) {
    static const int *const chosen = nullptr;
    static const int factors[] = {10, 20, 30};
    return chosen ? 0 : factors[i] * inner(i);
}

namespace {
struct Member {
    __attribute__((always_inline)) static int get(int i) {
        static const int values[] = {71, 72};
        return values[i];
    }
};
template <typename T> __attribute__((always_inline)) inline T generic(int i) {
    static const T values[] = {T(81), T(82)};
    return values[i];
}
} // namespace

int main(int argc, char **) {
    int i = argc; // 1
    if (table(i) != 6)
        return 1;
    if (text()[i] != 'y')
        return 2;
    counter()++;
    if (++counter() != 42)
        return 3;
    if (guarded(9).value != 9 || guarded(10).value != 9)
        return 4;
    if (outer(i) != 40)
        return 5;
    if (Member::get(i) != 72 || generic<int>(i) != 82 || generic<short>(0) != 81)
        return 6;
    return 0;
}
