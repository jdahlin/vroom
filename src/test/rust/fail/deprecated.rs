#![deny(deprecated, unsafe_code)]
#![allow(dead_code)]

#[deprecated]
fn old() {
    older();
}
#[deprecated(since = "1.0.0", note = "use `new`")]
fn older() {}
#[deprecated = "gone"]
mod inner {
    pub struct Thing;
    pub fn make() -> Thing {
        Thing
    }
}
struct Point {
    #[deprecated]
    x: i32,
}
trait Run {
    #[deprecated]
    fn run(&self) {}
}
impl Run for Point {}
#[deprecated]
macro_rules! nothing {
    () => {};
}

unsafe fn call() {}
unsafe trait Marked {}
unsafe impl Marked for Point {}
#[unsafe(no_mangle)]
fn symbol() {}
unsafe extern "C" {
    fn external();
}
#[allow(unsafe_code)]
fn allowed() {
    unsafe { call() }
}

fn main() {
    old();
    inner::make();
    let p = Point { x: 1 };
    let _ = p.x;
    p.run();
    nothing!();
    #[allow(deprecated)]
    old();
    unsafe { call() }
}
