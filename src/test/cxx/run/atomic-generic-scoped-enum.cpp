/* [ext:clang_atomic]: the generic __atomic_load, __atomic_store,
   __atomic_exchange and __atomic_compare_exchange take any trivially copyable
   object, a scoped enumeration's (libstdc++'s std::atomic<Enum>). */
enum class Status { A, B, C };
int main()
{
    Status s = Status::A, in = Status::B, out = Status::A;
    __atomic_store(&s, &in, 5);
    __atomic_load(&s, &out, 5);
    if (out != Status::B)
        return 1;
    Status wanted = Status::B, desired = Status::C, old = Status::A;
    __atomic_exchange(&s, &desired, &old, 5);
    if (old != Status::B || s != Status::C)
        return 2;
    if (!__atomic_compare_exchange(&s, &desired, &wanted, false, 5, 5))
        return 3;
    return s == Status::B ? 0 : 4;
}
