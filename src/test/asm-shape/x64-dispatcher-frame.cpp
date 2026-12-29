/* The variables of what is inlined into a dispatcher's cases, however deep, are at one place in the
 * frame, though their addresses are given to functions: no use of one reaches a use of another.
 *
 * Why: clang's CFGBuilder::Visit had a frame of 1144 bytes (clang's own: 264) with the variables of
 * all it inlines beside each other, and a comma expression 7786 deep ran out of stack.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * TEXT: dispatch: \tsubq\t\$[34]\d\d, %rsp
 * TEXT: in_loop: \tsubq\t\$[3-9]\d\d, %rsp
 */
struct Object {
    char bytes[100];
};
void fill(Object &);
static void leaf(int more)
{
    Object x;
    fill(x);
    if (more) {
        Object y;
        fill(y);
    }
}
static void first(int more)
{
    Object a;
    fill(a);
    leaf(more);
}
static void second(int more)
{
    Object b;
    fill(b);
    leaf(more + 1);
    Object c;
    fill(c);
}
static void third(int more)
{
    leaf(more);
    leaf(more + 2);
}
extern "C" void dispatch(int kind, int more)
{
    switch (kind) {
    case 0: first(more); return;
    case 1: second(more); return;
    case 2: third(more); return;
    case 3: {
        Object z;
        fill(z);
        return;
    }
    }
}
/* (all three are in use together) */
void join(Object &, Object &);
extern "C" void in_loop(int count)
{
    Object a, b, c;
    for (int k = 0; k < count; k++) {
        join(a, b);
        join(b, c);
    }
}
