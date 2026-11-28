/* [over.match.oper]/4: no user-defined conversion of the left operand for
   a built-in assignment, so a class with a conversion function and a
   member operator+= takes `a += b` (std::atomic<uint64_t>'s
   counter += victim.counter in Highway's thread_pool_test) */
struct counter {
    unsigned long value;
    operator unsigned long() const { return value; }
    unsigned long operator+=(unsigned long add) { return value += add; }
};
int main()
{
    counter a{3}, b{4};
    a += b;
    a += 2;
    return a.value == 9 ? 0 : 1;
}
