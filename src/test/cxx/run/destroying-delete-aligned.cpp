// [expr.delete]/10.3: among destroying operator deletes the one with an
// alignment is preferred for a type of new-extended alignment, the one
// without for another; /10.4: then the one without a size
namespace std {
using size_t = decltype(sizeof(0));
enum class align_val_t : size_t {};
struct destroying_delete_t { explicit destroying_delete_t() = default; };
}
using std::align_val_t;
using std::destroying_delete_t;
using std::size_t;
static size_t called;
struct alignas(64) aligned_over_sized {
    int x;
    void operator delete(aligned_over_sized *, destroying_delete_t, size_t) { called = 1; }
    void operator delete(aligned_over_sized *, destroying_delete_t, align_val_t a) { called = 1000 + static_cast<size_t>(a); }
};
struct alignas(32) with_both {
    int x[16];
    void operator delete(with_both *, destroying_delete_t, size_t) { called = 1; }
    void operator delete(with_both *, destroying_delete_t, size_t n, align_val_t a) { called = n * 100 + static_cast<size_t>(a); }
};
struct ordinary {
    int x;
    void operator delete(ordinary *, destroying_delete_t, align_val_t) { called = 1; }
    void operator delete(ordinary *, destroying_delete_t, size_t n) { called = n; }
};
struct only_aligned {
    int x;
    void operator delete(only_aligned *, destroying_delete_t, align_val_t a) { called = 50 + static_cast<size_t>(a); }
};
static aligned_over_sized a;
static with_both b;
static ordinary c;
static only_aligned d;

int main()
{
    delete &a;
    if (called != 1064)
        return 1;
    delete &b;
    if (called != 6432)
        return 2;
    delete &c;
    if (called != 4)
        return 3;
    delete &d;
    if (called != 54)
        return 4;
    return 0;
}
