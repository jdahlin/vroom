/* Two impls of a type may not both have a name; those of different types may. */
struct Plain;
struct Of<T>(T);
struct Pair<A, B>(A, B);
trait Known {}
trait Other {}

impl Known for u8 {}

impl Plain {
    fn first(&self) {}
    const BOTH: i32 = 1;
    fn BOTH() {}
}

impl Plain {
    fn first() {}
    fn second() {}
}

impl<T> Of<T> {
    fn of_all(&self) {}
}

impl Of<u32> {
    fn of_all(&self) {}
    fn of_one(&self) {}
}

impl Of<u64> {
    fn of_one(&self) {}
}

impl<T: Known> Of<T> {
    fn of_known(&self) {}
}

impl<T: Other> Of<T> {
    fn of_known(&self) {}
}

impl<T: Known> Pair<T, u8> {
    fn paired(&self) {}
}

impl<T> Pair<Of<T>, u8> {
    fn paired(&self) {}
}

impl<T> Pair<T, T> {
    const SAME: i32 = 1;
}

impl Pair<u8, u16> {
    const SAME: i32 = 1;
}

fn main() {}
