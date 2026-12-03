// [class.copy.assign]/2: a member whose operator= takes a non-const
// reference makes the implicit operator X&(X&); assigning from a const
// source, in an unevaluated operand too, has no viable function.
struct NonConstCopy {
  NonConstCopy();
  NonConstCopy &operator=(NonConstCopy &);
};
struct Holder {
  Holder();
  NonConstCopy member;
};
struct Derived : NonConstCopy {
  Derived();
};

int main()
{
    static_assert(!__is_assignable(Holder &, const Holder &), "const source");
    static_assert(__is_assignable(Holder &, Holder &), "non-const source");
    static_assert(!__is_assignable(Holder, const Holder &), "prvalue, const");
    static_assert(!__is_assignable(Derived, const Derived &), "base, const");
    static_assert(__is_assignable(Derived, Derived &), "base, non-const");
    return 0;
}
