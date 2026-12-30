#![deny(dead_code)]

pub fn exported() {
    helper();
}
fn helper() {}
fn unused() {
    also_unused();
    fn within() {}
}
fn also_unused() {
    unused();
}
struct Point {
    x: i32,
    y: i32,
    _z: i32,
}
struct Pair(i32, i32, ());
#[derive(Debug, Clone)]
struct Shown {
    only_shown: i32,
}
#[derive(PartialEq)]
struct Compared {
    one: i32,
}
struct Never;
impl Never {
    fn method(&self) {}
    fn make() {}
}
enum Kind {
    Made,
    OnlyMatched,
    Again,
}
trait Used {
    fn used(&self);
    fn unused(&self) {}
}
trait Unused {}
impl Used for Point {
    fn used(&self) {
        by_impl();
    }
}
impl Unused for Point {}
fn by_impl() {}
const LIMIT: i32 = 1;
static COUNT: i32 = 1;
type Alias = i32;
#[allow(dead_code)]
fn may_be() {
    by_it();
}
fn by_it() {}
mod inner {
    pub struct Hidden;
    pub fn shown() {}
    pub fn hidden() {}
}
pub use inner::shown;
struct Seen;
struct NotSeen;

fn main() {
    let mut p = Point { x: 1, y: 2, _z: 3 };
    p.y = p.x;
    p.used();
    let q = Pair(1, 2, ());
    let Pair(a, _, _) = q;
    let _ = Shown { only_shown: a }.clone();
    let _ = Compared { one: 1 } == Compared { one: 2 };
    let _ = |Seen| {};
    match Kind::Made {
        Kind::Made => {}
        Kind::OnlyMatched => {}
        Kind::Again => {
            let _ = Kind::Again;
        }
    }
}
