// simplify-unrolled: the conditions of an unrolled loop's copies are constants:
// they fold away.
// ROW: simplify-unrolled
// CHECK-NOT: main: icmp
void abort(void);
struct s {
    int value;
    const char *string;
};
int main(void)
{
    for (int i = 0; i < 4; i++) {
        struct s *t = &(struct s){3, "hey there"};
        if (t->value != 3)
            abort();
        t->value = 4;
    }
    return 0;
}
