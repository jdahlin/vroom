/* A number whose type is still open has the methods that a trait gives numbers;
   one of its type's own that has the name (usize::ilog, f64::powi) is none of
   its. */
/* rust-run-edition: 2021 */
/* rust-run-needs: newer std */
pub trait Bits: Sized {
    fn ilog(self) -> usize;
}
impl Bits for usize {
    fn ilog(self) -> usize {
        size_of::<Self>() * 8 - self.leading_zeros() as usize
    }
}
trait Power: Sized {
    fn powi(self) -> &'static str;
}
impl Power for f64 {
    fn powi(self) -> &'static str {
        "the trait's"
    }
}
fn take(a: usize) -> usize {
    a
}
fn main() {
    let shift = take(6);
    let mut a = 1 << shift;
    a = a.min(1 << take(9));
    println!("{} {}", a.ilog(), take(a));
    println!("{}", 2.0.powi());
}
