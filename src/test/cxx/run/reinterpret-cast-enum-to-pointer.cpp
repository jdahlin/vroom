// [expr.reinterpret.cast]/5: a value of enumeration type can be explicitly
// converted to a pointer.

enum Space { kNew = 1, kOld = 2 };
enum class Scoped : unsigned long { kA = 16 };

int main() {
    void *p = reinterpret_cast<void *>(kOld);
    void *q = reinterpret_cast<void *>(Scoped::kA);
    if (reinterpret_cast<unsigned long>(p) != 2)
        return 1;
    if (reinterpret_cast<unsigned long>(q) != 16)
        return 2;
    return 0;
}
