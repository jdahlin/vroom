/* A function's address loaded for one call is read by the call itself (callq *16(%rax)), and by a
 * tail call where the epilogue leaves the address registers alone (jmpq *24(%rax)), as clang.
 *
 * Why: every virtual call had one instruction more than clang's (Skia's SkCanvas, SkBlitter and
 * SkShader interfaces; the memset benches).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * TEXT: virtual_call: \tcallq\t\*16\(%rax\)
 * TEXT: swapped_arguments: \tcallq\t\*16\(%rax\)
 * TEXT: field_call: \tcallq\t\*16\(%r[a-z0-9]+\)
 * TEXT: global_call: \tcallq\t\*_ZL4hook\(%rip\)
 * TEXT: table_call: \tcallq\t\*table\(,%r[a-z]+,8\)|\tcallq\t\*\(%r[a-z0-9]+,%r[a-z0-9]+,8\)
 * TEXT: virtual_tail: \tjmpq\t\*24\(%rax\)
 * TEXT: global_tail: \tjmpq\t\*_ZL4hook\(%rip\)
 *
 * Not where an argument's move writes the address register first, the address is read again, a
 * store stands between, the load is volatile, or the epilogue restores the base register:
 * TEXT: base_is_argument: \tcallq\t\*%r[a-z0-9]+\n
 * TEXT: read_twice: \tcallq\t\*%r[a-z0-9]+\n
 * TEXT: store_between: \tcallq\t\*%r[a-z0-9]+\n
 * TEXT: volatile_load: \tcallq\t\*%r[a-z0-9]+\n
 * TEXT: tail_from_saved_base: \tjmpq\t\*%r[a-z0-9]+
 */
struct Shape {
    virtual void a();
    virtual void b();
    virtual int c(int);
    virtual int d();
};
struct Hooks {
    long tag;
    int (*run)(int);
    int (*stop)(Hooks *);
};
using Hook = int (*)(int);
static Hook hook;
static Hook table[8];

extern "C" {
void set(Hook h, int i)
{
    hook = h;
    table[i] = h;
}
int virtual_call(Shape *s, int i)
{
    return s->c(i) + 1;
}
int swapped_arguments(int i, Shape *s)
{
    return s->c(i) + 1;
}
int field_call(Hooks *h)
{
    return h->stop(h) + 1;
}
int global_call(int i)
{
    return hook(i) + 1;
}
int table_call(int i, unsigned long k)
{
    return table[k](i) + 1;
}
int virtual_tail(Shape *s)
{
    return s->d();
}
int global_tail(int i)
{
    return hook(i);
}
int base_is_argument(Hook *hooks, int i)
{
    return hooks[1](i) + 1;
}
int read_twice(Hooks *h, Hook *out)
{
    Hook run = h->run;
    int result = run(1);
    *out = run;
    return result;
}
int store_between(Hooks *h, Hook other)
{
    Hook run = h->run;
    h->run = other;
    return run(1) + 1;
}
int volatile_load(Hook volatile *h)
{
    return (*h)(1) + 1;
}
int tail_from_saved_base(Hooks *h)
{
    h->run(2);
    return h->run(1);
}
}
