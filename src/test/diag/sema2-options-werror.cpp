/* diag-vxx-flags: -std=c++20 -fsema2 -Werror -Wno-error=constant-conversion */
/* sema2: -Werror, but for a group and what a pragma makes a warning */
struct Pair {
    int a, b;
};
unsigned char narrow = 300;
Pair order() { return Pair{.b = 1, .a = 2}; }
char *text = "abc";
void statements(int a)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconstant-conversion"
    unsigned char quiet = 301;
#pragma GCC diagnostic pop
    unsigned char loud = 302;
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wunused-comparison"
    a == 2;
#pragma GCC diagnostic pop
    a == 3;
#pragma GCC diagnostic warning "-Wshift-count-overflow"
    a = 1 << 40;
    switch (a) {
    case 3 ... 2:
        break;
    }
}
