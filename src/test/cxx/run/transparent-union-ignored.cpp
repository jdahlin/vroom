/* clang ignores transparent_union in C++ (with a warning): the union is
   an ordinary one */
union Tu3 {
    int x;
    float f;
} __attribute__((transparent_union));
static int take(Tu3 u) { return u.x; }
int main()
{
    Tu3 u;
    u.x = 5;
    if (take(u) != 5)
        return 1;
    return 0;
}
