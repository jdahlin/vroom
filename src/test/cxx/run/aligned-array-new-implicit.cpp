/* cxx-run-flags: -std=c++17 */
/* the implicitly declared aligned array forms of operator new[] and
   operator delete[] ([new.delete.array]), named before <new> */
namespace std {
typedef decltype(sizeof(0)) size_t;
enum class align_val_t : size_t {};
}
struct alignas(64) O {
    int x;
};
int main()
{
    void *p = operator new[](128, (std::align_val_t)64);
    if (reinterpret_cast<unsigned long>(p) % 64 != 0)
        return 1;
    operator delete[](p, (std::align_val_t)64);
    O *a = new ((std::align_val_t)64) O[4];
    a[3].x = 7;
    if (a[3].x != 7)
        return 2;
    return 0;
}
