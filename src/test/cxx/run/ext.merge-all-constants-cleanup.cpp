/* cxx-run-flags: -std=c++20 -w -fmerge-all-constants */
/* vtest-expect exit=0
   [ext:gnu_attributes]: with -fmerge-all-constants a constant with a cleanup
   attribute is an object of its block, whose end calls the function (clang
   merges it, and calls nothing) */
struct Pair {
    int a, b;
};
int cleaned = 0;
void clean(const Pair *p) { cleaned = cleaned * 10 + p->a; }
void clean_array(const int (*p)[2]) { cleaned = cleaned * 10 + (*p)[1]; }

int main()
{
    {
        __attribute__((cleanup(clean))) const Pair first = {1, 2};
        __attribute__((cleanup(clean))) constexpr Pair second = {3, 4};
        __attribute__((cleanup(clean_array))) const int third[2] = {5, 6};
        if (cleaned)
            return 1;
    }
    if (cleaned != 631)
        return 2;
    return 0;
}
