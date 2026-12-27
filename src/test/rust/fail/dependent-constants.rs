/* The type of a const parameter names no other parameter */
struct A<T, const N: T>(T);
struct B<const N: usize, const M: [u8; N]>;
struct C<'a, const N: &'a u8>(&'a u8);
struct D<const N: [u8; N]>;
trait E<T> { fn f<const N: T>(); }
struct F<const N: usize, T>([T; N]);
fn main() {}
