/*
 * At -O0 every variable is in memory, without -g too (doc/PLAN-debuginfo.md,
 * "Decision"): -g then finds each in the frame and changes no code.  The
 * parameter, the local and `this` are stored where the function begins, and
 * the sum reads them back.
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * TEXT: _ZN5Count3addEi: \tmovq\t%rdi, -?[0-9]*\(%r[bs]p\)
 * TEXT: _ZN5Count3addEi: \tmovl\t%esi, -?[0-9]*\(%r[bs]p\)
 * TEXT: _Z5localv: \tmovl\t(\$7|%e[a-d]x), -?[0-9]*\(%r[bs]p\)
 */
struct Count {
    int held;
    int add(int more);
};

int Count::add(int more)
{
    return held + more;
}

int local()
{
    int seven = 7;
    return seven;
}
