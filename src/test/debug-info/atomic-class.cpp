/* vtest debug-values: _Atomic of a class whose members are described later, as what is behind a pointer is: a class of
   its own, and two that refer to each other */
struct Inside;
struct Holder {
    _Atomic(Holder *) next;
    Inside *inside;
};
struct Inside {
    _Atomic(Holder) *owner;
    int depth;
};
struct Alone {
    int value;
};

__attribute__((noinline)) static int
work(_Atomic(Alone) *alone, _Atomic(Inside) *shared, Inside *inside)
{
    int depth = inside->depth;
    return depth + (alone != nullptr) + (shared != nullptr); /* STOP */
}

int main()
{
    _Atomic(Alone) alone = Alone{4};
    Inside inside = {nullptr, 3};
    return work(&alone, nullptr, &inside) == 0;
}
/* PRINT depth inside->depth inside->owner shared sizeof(*alone) sizeof(*inside) */
/* WHATIS alone shared inside inside->owner */
