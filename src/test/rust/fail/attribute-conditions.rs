/* What a cfg is not */
#[cfg] struct A;
#[cfg()] struct B;
#[cfg(a, b)] struct C;
#[cfg(not())] struct D;
#[cfg(not(a, b))] struct E;
#[cfg(a::b)] struct F;
#[cfg("a")] struct G;
#[cfg(a = 1)] struct H;
#[cfg(some(a))] struct I;
#[cfg(all(a, any(b, 1)))] struct J;
#[cfg_attr()] struct K;
#[cfg_attr(a)] struct L;
#[cfg_attr(all(), cold = 1)] fn m() {}
#[cfg(all(any(), not(b),),)] struct N;
fn main() {
    if cfg!(a = 1) || cfg!(a, b) || cfg!(none(b)) || cfg!(not(b),) {}
}
