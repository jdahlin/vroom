/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.while], [stmt.do], [stmt.for], [stmt.break],
   [stmt.cont]: each loop's test before (after, of do) the body, the for's
   init-statement and expression, break and continue of the innermost
   loop, and the body's objects destroyed on every exit; [expr.pre.incr],
   [expr.post.incr]: ++ and -- */
int events;
struct Counted {
    int id;
    Counted(int id) : id(id) { events = events * 10 + id; }
    ~Counted() { events = events * 10 + id + 5; }
};

int sum_to(int n)
{
    int sum = 0;
    for (int i = 1; i <= n; i++)
        sum += i;
    return sum;
}

int digits(unsigned v)
{
    int n = 0;
    do {
        n++;
        v /= 10;
    } while (v);
    return n;
}

int main()
{
    if (sum_to(10) != 55 || digits(0) != 1 || digits(12345) != 5)
        return 1;
    int i = 0;
    while (i < 100) {
        i++;
        if (i % 2)
            continue;
        if (i == 10)
            break;
    }
    if (i != 10)
        return 2;
    int pairs = 0;
    for (int a = 0; a < 4; a++)
        for (int b = 0; b < 4; b++) {
            if (b > a)
                break;
            pairs++;
        }
    if (pairs != 10)
        return 3;
    events = 0;
    for (int k = 1; k <= 2; k++) {
        Counted c(k);
        if (k == 2)
            break;
    }
    if (events != 1627)
        return 4;
    events = 0;
    for (int k = 1; k <= 2; k++) {
        Counted c(k);
        continue;
    }
    if (events != 1627)
        return 5;
    int n = 0;
    for (;;) {
        if (++n == 3)
            break;
    }
    if (n != 3)
        return 6;
    do
        n--;
    while (n > 0);
    if (n != 0)
        return 7;
    int a = 5;
    int b = a++;
    int c = --a;
    if (b != 5 || c != 5 || a != 5)
        return 8;
    unsigned char wrap = 255;
    wrap++;
    double d = 1.5;
    ++d;
    if (wrap != 0 || d != 2.5 || (++a)++ != 6 || a != 7)
        return 9;
    return 0;
}
