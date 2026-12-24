// values whose size is not known

fn by_value<T: ?Sized>(x: &T) -> T {
    loop {}
}
fn first() {
    by_value("a");
}
fn main() {
    first();
    let s = *"abc";
}
