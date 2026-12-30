// the only impl asks for itself: an overflow; of two, each is tried, and none is for it
trait Only {}
impl<T: Only> Only for T {}

trait Several {}
impl<T: Several> Several for (T,) {}
impl<T: Several> Several for Option<T> {}

fn several<T: Several>(_: T) {}
fn only<T: Only>(_: T) {}

fn main() {
    several((1,));
    only(1);
}
