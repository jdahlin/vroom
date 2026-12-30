// one error is all that is said of what is wrong
struct Twice<T, T>(T);
struct Misplaced<T, 'a>(&'a ());
type Same<T, T> = Option<T>;

struct Value<T, const N: T>(T);
fn given(_: Value<u8, { [1] }>) {}

unsafe extern "C" {
    fn with_body() {
        impl Copy for u8 {}
    }
}

trait Unfinished {
    fn wrong(&a self);
}
impl Unfinished for u8 {
    fn wrong(&self) {}
}

fn block() {
    const async fn f() {}
}

fn main() {}
