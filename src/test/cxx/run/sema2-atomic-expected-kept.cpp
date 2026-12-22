// std: c++20
/* cxx-run-flags: -fsema2 */
/* [ext:clang_atomic]: a compare-exchange writes `expected` only when it
   fails: here it is in read-only memory, where any store ends the program */
struct Three {
    char c[3];
};

const int four = 4;
const Three three = {{1, 2, 3}};
int plain = 4;
_Atomic(int) atomic = 4;
_Atomic(Three) padded = Three{{1, 2, 3}};

int main()
{
    if (!__atomic_compare_exchange_n(&plain, const_cast<int *>(&four), 5, false,
                                     5, 5) ||
        plain != 5)
        return 1;
    if (!__c11_atomic_compare_exchange_strong(
            &atomic, const_cast<int *>(&four), 6, 5, 5) ||
        atomic != 6)
        return 2;
    if (!__c11_atomic_compare_exchange_strong(
            &padded, const_cast<Three *>(&three), Three{{4, 5, 6}}, 5, 5))
        return 3;
    /* a failed one writes what it found */
    int expected = 1;
    if (__atomic_compare_exchange_n(&plain, &expected, 7, false, 5, 5) ||
        expected != 5 || plain != 5)
        return 4;
    Three other = {{1, 2, 3}};
    if (__c11_atomic_compare_exchange_strong(&padded, &other, Three{{7, 8, 9}},
                                             5, 5) ||
        other.c[0] != 4 || other.c[2] != 6)
        return 5;
    return 0;
}
