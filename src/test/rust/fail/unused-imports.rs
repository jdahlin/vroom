// imports that nothing uses, and those of what is there without them
#![deny(unused_imports, redundant_imports)]
#![allow(dead_code)]

mod shapes {
    pub struct Circle;
    pub struct Square;
    pub trait Area {
        fn area(&self) -> u32 {
            1
        }
    }
    impl Area for Circle {}
    pub mod deep {
        pub fn f() {}
    }
}

use shapes::Circle;
use shapes::Square;
use shapes::{deep, Area};

mod all {
    use crate::shapes::*;
    pub fn f() {}
}

mod some {
    use crate::shapes::{Circle, Square as Box4};
    pub fn f(_: Circle) {}
}

mod for_names {
    // (a trait's method uses it)
    use crate::shapes::Area as _;
    pub fn f(c: crate::Circle) -> u32 {
        c.area()
    }
}

fn main() {
    use shapes::Circle;
    let _ = Circle;
    some::f(Circle);
    all::f();
    for_names::f(Circle);
}
