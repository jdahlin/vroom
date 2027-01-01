/* A small function that calls itself is copied into itself, three copies deep, as GCC does: fib's last
 * call is a loop (tail-recursion), so it is four loops in one another then.
 *
 * Why: fib(38) took 327 million cycles and takes 133 (GCC 141, clang 327); the sum of a tree, half the cycles.
 * A function that spends its time in loops stays as it is.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * COUNT: fib: subq\t\$2, : 4
 * COUNT: fib: callq: 1
 * COUNT: sorted: callq: 1..2
 */
extern "C" {
long fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
void sorted(int *v, int low, int high)
{
    if (low >= high)
        return;
    int pivot = v[(low + high) / 2], i = low, j = high;
    while (i <= j) {
        while (v[i] < pivot)
            i++;
        while (v[j] > pivot)
            j--;
        if (i <= j) {
            int t = v[i];
            v[i] = v[j];
            v[j] = t;
            i++;
            j--;
        }
    }
    sorted(v, low, j);
    sorted(v, i, high);
}
}
