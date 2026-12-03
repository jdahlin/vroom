/* [meta.unary.prop] is_trivially_constructible: a defaulted move
   constructor beside a user-provided copy constructor is the one an
   rvalue selects ([over.ics.rank]/3.2.3), and a reference bound directly
   to an object of its class calls nothing ([dcl.init.ref]/5) (LLVM's
   TypeTraitsTest) */
struct B {
    B(const B &);
    B(B &&) = default;
};
struct Z {
    Z(const Z &);
    Z(Z &&);
};
static_assert(__is_trivially_constructible(B, B &&), "B from B&&");
static_assert(!__is_trivially_constructible(B, const B &), "B from const B&");
static_assert(__is_trivially_constructible(Z &, Z &), "Z& from Z&");
static_assert(__is_trivially_constructible(Z &&, Z &&), "Z&& from Z&&");
static_assert(!__is_trivially_constructible(Z, Z &&), "Z from Z&&");
int main()
{
    return 0;
}
