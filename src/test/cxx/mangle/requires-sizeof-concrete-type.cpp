// [abi:expressions]: non-dependent sizeof(T) in a requires-clause folds to its
// size_t literal (Lm <size> E).

using i32 = int;

template <typename T>
int pick(T)
    requires(sizeof(T) <= sizeof(i32))
{
    return 1;
}

int caller() { return pick(42); }
