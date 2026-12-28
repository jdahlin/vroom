/* __extension__ gives no extension warning in the expression or declaration it is before (GCC manual, Alternate
   Keywords), glibc's assert among them, whose ({ is from a macro: lz4 has -pedantic-errors */
//% flags -std=gnu17 -pedantic
#define CHECK(e) __extension__ ({ if (e) ; else __builtin_abort(); })
__extension__ struct empty { int count; int rest[0]; };
struct warned { int count; int rest[0]; };
void f(int *p)
{
    CHECK(p);
    __extension__ int none[0];
    int also[0];
    int one = __extension__ ({ int inner[0]; (void)inner; 1; });
    int two = ({ 2; });
    (void)none; (void)also; (void)one; (void)two;
}
