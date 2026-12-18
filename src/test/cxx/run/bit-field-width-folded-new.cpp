/* cxx-run-flags: -std=c++11 */
/* Before C++20 a new-expression is no constant expression, but a bit-field
   width that folds is accepted with a warning, as clang does. */
constexpr int *none = 0;

struct T {
    int n : *new int(4);
    int m : (delete none, 2);
};

int main()
{
    T t = {1, 1};
    if (sizeof(T) != 4 || t.n != 1 || t.m != 1)
        return 1;
    return 0;
}
