/* A const parameter is only given where its own type is asked for */
struct A<const N: i128>(pub [u8; N]);
struct B<const N: u8, const M: usize>([u8; M]);
fn f<const N: usize>() {}
fn g<const K: u32>() { f::<K>(); let _ = [0u8; K]; }
trait T { const C: u8; }
impl<const N: u64> T for A<N> { const C: u8 = 0; }
fn h<const N: u8, const M: usize>(b: B<M, M>) {}
fn main() {}
