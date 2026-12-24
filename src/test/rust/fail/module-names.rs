/* names that may not be named, or have two meanings */
mod a {
    pub fn f() {}
}
mod b {
    pub fn f() {}
}
mod both {
    pub use super::a::*;
    pub use super::b::*;
}
mod through {
    pub use super::both::*;
}

mod hidden {
    pub struct Pair(i32);
    impl Pair {
        pub fn new() -> Pair {
            Pair(1)
        }
        fn private(&self) {}
        fn associated() {}
    }
}
use hidden::Pair;

#[cfg_attr(all(), derive(Clone))]
struct Cloned;
#[cfg_attr(any(), derive(Clone))]
struct Plain;

fn main() {
    through::f();
    let pair = Pair::new();
    pair.private();
    Pair::associated();
    let made = Pair(2);
    let _ = Cloned.clone();
    let _ = Plain.clone();
}
