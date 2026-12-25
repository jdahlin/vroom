// no more is known of such a result than its bounds, and `dyn` cannot have it
trait S {
    fn items(&self) -> impl Iterator<Item = u32>;
    fn small(&self) -> impl Copy;
}
struct Right;
impl S for Right {
    fn items(&self) -> impl Iterator<Item = u32> {
        0..3
    }
    fn small(&self) -> u32 {
        1
    }
}
fn no_more_than_the_bounds<T: S>(t: T) -> u32 {
    t.small()
}
fn object(_: &dyn S) {}
fn main() {
    no_more_than_the_bounds(Right);
}
