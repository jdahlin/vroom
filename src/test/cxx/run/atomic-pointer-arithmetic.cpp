/* [ext:clang_atomic] __c11_atomic_fetch_add and __c11_atomic_fetch_sub on an
   atomic pointer add a number of elements, as pointer arithmetic does
   (clang scales by the pointee's size); the GNU __atomic_fetch_add and
   __atomic_add_fetch, and __sync_fetch_and_add, add a number of bytes */
struct wide {
    char bytes[12];
};
static _Atomic(wide *) cursor;
static _Atomic(int *) ints;

int main()
{
    wide array[6];
    int numbers[6];
    __c11_atomic_init(&cursor, array);
    wide *before = __c11_atomic_fetch_add(&cursor, 3, __ATOMIC_SEQ_CST);
    if (before != array || __c11_atomic_load(&cursor, __ATOMIC_SEQ_CST) !=
                               array + 3)
        return 1;
    before = __c11_atomic_fetch_sub(&cursor, 1, __ATOMIC_SEQ_CST);
    if (before != array + 3 ||
        __c11_atomic_load(&cursor, __ATOMIC_SEQ_CST) != array + 2)
        return 2;
    __c11_atomic_init(&ints, numbers);
    __c11_atomic_fetch_add(&ints, 2, __ATOMIC_RELAXED);
    if (__c11_atomic_load(&ints, __ATOMIC_RELAXED) != numbers + 2)
        return 3;
    int *plain = numbers;
    __atomic_fetch_add(&plain, 8, __ATOMIC_SEQ_CST);
    if (plain != numbers + 2)
        return 4;
    int *now = __atomic_add_fetch(&plain, 4, __ATOMIC_SEQ_CST);
    if (now != numbers + 3 || plain != numbers + 3)
        return 5;
    return 0;
}
