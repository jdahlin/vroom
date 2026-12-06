/* cxx-run-flags: -std=c++20 */
/* Constant evaluation: C++17's operand order ([expr.ass]/1 right operand
   first, [expr.sub]/1 and [expr.call]/8 left to right), a switch that jumps
   into a loop's body ([stmt.switch]/5), a call of a void consteval function
   evaluated for its effects, and a constexpr function template's
   specialization that escalates to an immediate function ([expr.const]/18,
   P2564R3). */
#include <stdio.h>

constexpr int order_of_assignment()
{
    int log = 0;
    int a[2] = {0, 0};
    int i = 0;
    /* the right operand first: log becomes 1, then 12 */
    a[(log = log * 10 + 2, i)] = (log = log * 10 + 1);
    return log;
}
static_assert(order_of_assignment() == 12);

constexpr int add(int a, int b) { return a * 10 + b; }

constexpr int order_of_arguments()
{
    int n = 0;
    int r = add(++n, ++n);
    return r;
}
static_assert(order_of_arguments() == 12);

/* Duff's device: case labels inside the loop's body */
constexpr int duff(int count)
{
    int copied = 0;
    int n = (count + 3) / 4;
    switch (count % 4) {
    case 0:
        do {
            copied++;
        case 3:
            copied++;
        case 2:
            copied++;
        case 1:
            copied++;
        } while (--n > 0);
    }
    return copied;
}
static_assert(duff(7) == 7);
static_assert(duff(8) == 8);
static_assert(duff(1) == 1);

consteval void check(int v)
{
    int local = v;
    local++;
}

consteval int twice(int v) { return 2 * v; }

/* escalates: twice(t) is not constant in it, so f<int> is immediate */
template <typename T> constexpr int f(T t) { return twice(t) + 1; }

int run(int v)
{
    check(3);
    return v + f(20);
}

int main()
{
    printf("%d %d %d\n", order_of_assignment(), order_of_arguments(),
           duff(7));
    printf("%d\n", run(1));
    return 0;
}
