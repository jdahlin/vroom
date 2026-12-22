/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_conditional_omitted]: a ?: b of vectors, lane by lane; a is
   evaluated once */
typedef int v4 __attribute__((vector_size(16)));
typedef int e4 __attribute__((ext_vector_type(4)));
int calls;
v4 value() { calls++; return v4{0, -2, 3, 0}; }
e4 lanes() { calls++; return e4{0, -2, 3, 0}; }
template <class V> V pick(V a, V b) { return a ?: b; }
static int vectors()
{
    v4 r = value() ?: v4{7, 8, 9, 10};
    if (calls != 1 || r[0] != 7 || r[1] != -2 || r[2] != 3 || r[3] != 10) return 1;
    v4 s = value() ?: 5;
    if (calls != 2 || s[0] != 5 || s[1] != -2) return 2;
    e4 t = lanes() ?: e4{7, 8, 9, 10};
    if (calls != 3 || t[0] != 7 || t[1] != -2 || t[2] != 9 || t[3] != 10) return 3;
    v4 x = {0, 1, 0, 1}, y = {4, 4, 4, 4};
    v4 u = x ?: y, w = pick(x, y);
    if (u[0] != 4 || u[1] != 1 || w[2] != 4 || w[3] != 1) return 4;
    return 0;
}
int main()
{
    return vectors();
}
