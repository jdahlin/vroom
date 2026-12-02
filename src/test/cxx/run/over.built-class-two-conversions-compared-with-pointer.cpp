/* [over.built]/15, [over.match.oper]/3.3: a class with conversion functions
   to both void * and an integer type, compared with a const void *: the
   only built-in candidate that is viable converts the class by operator
   void *() ([conv.qual] to const void *) (V8's base::Stack::StackSlot). */
struct Slot {
    unsigned long value;
    operator void *() const { return reinterpret_cast<void *>(value); }
    operator unsigned long() const { return value; }
};

static bool within(Slot low, const void *p, Slot high)
{
    return low <= p && p <= high;
}

/* [over.match.best]/2.2: Slot - unsigned long: the conversion to
   unsigned long is exact for the right operand, the pointer candidates need
   an integral conversion of it (V8's StackSlot - kLimitSize) */
static unsigned long below(Slot s, unsigned long n)
{
    return s - n;
}

int main()
{
    if (below(Slot{100}, 30) != 70)
        return 3;
    int x = 0;
    Slot low{reinterpret_cast<unsigned long>(&x) - 4};
    Slot high{reinterpret_cast<unsigned long>(&x) + 4};
    if (!within(low, &x, high))
        return 1;
    Slot above{reinterpret_cast<unsigned long>(&x) + 8};
    if (within(low, &x, Slot{0}) || within(above, &x, high))
        return 2;
    return 0;
}
