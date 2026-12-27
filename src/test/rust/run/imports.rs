/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
#![allow(unused_imports, dead_code)]

/* what globs, renames, traits and primitive types bring into a scope
   (reference.items.use) */

mod shapes {
    pub trait Area {
        fn area(&self) -> u32;
        fn unit() -> u32 {
            1
        }
    }
    #[derive(Debug, Clone, Copy)]
    pub struct Square(pub u32);
    impl Area for Square {
        fn area(&self) -> u32 {
            self.0 * self.0
        }
    }
    pub fn name() -> &'static str {
        "shapes"
    }
    pub mod inner {
        pub fn name() -> &'static str {
            "inner"
        }
    }
}

/* the same item by two globs is no ambiguity */
mod first {
    pub use crate::shapes::*;
}
mod second {
    pub use crate::shapes::*;
    pub fn only_here() -> u32 {
        7
    }
}
use first::*;
use second::*;

/* the module and what it holds */
use shapes::inner::{self, name as inner_name};

/* a trait without a name is in scope, by a glob too */
mod nameless {
    pub trait Twice {
        fn twice(&self) -> u32;
    }
    impl Twice for u32 {
        fn twice(&self) -> u32 {
            *self * 2
        }
    }
    pub mod prelude {
        pub use super::Twice as _;
    }
}
use nameless::prelude::*;

/* globs of each other */
mod left {
    pub use super::right::*;
    pub fn from_left() -> u32 {
        1
    }
}
mod right {
    pub use super::left::*;
    pub fn from_right() -> u32 {
        2
    }
}

/* the nearer name hides a glob's */
fn name() -> &'static str {
    "own"
}

fn main() {
    println!("{} {}", Square(4).area(), Square::unit());
    println!("{} {} {}", name(), inner::name(), inner_name());
    println!("{} {}", only_here(), 21u32.twice());
    println!("{} {}", left::from_right(), right::from_left());
    println!("{:?}", first::Square(2));
}
