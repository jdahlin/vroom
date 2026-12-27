// modules: inline and in files, paths, `use`, visibility, cfg, items in blocks
#![allow(dead_code)]

// shapes.rs beside this file would be modules.rs's: it is in modules/
#[path = "modules/shapes.rs"]
mod shapes;
#[path = "modules/elsewhere/odd_name.rs"]
mod renamed;

mod outer {
    pub const LEVEL: u32 = 1;
    fn hidden() -> &'static str { "outer::hidden" }
    pub mod inner {
        pub const LEVEL: u32 = super::LEVEL + 1;
        pub fn call() -> &'static str { super::hidden() }
        pub fn levels() -> (u32, u32, u32) { (LEVEL, super::LEVEL, self::deepest::LEVEL) }
        pub mod deepest {
            pub(in crate::outer) fn restricted() -> u32 { 30 }
            pub(crate) fn everywhere() -> u32 { crate::outer::inner::LEVEL * 10 }
            pub const LEVEL: u32 = super::super::LEVEL + super::LEVEL;
        }
    }
    pub fn through() -> u32 { inner::deepest::restricted() + inner::deepest::everywhere() }
    // the same name in both namespaces
    #[derive(Debug, Clone, Copy, PartialEq)]
    pub struct Both { pub value: i32 }
    #[allow(non_snake_case)]
    pub fn Both(value: i32) -> Both { Both { value } }
}

// a facade: private names given on under others
mod facade {
    mod parts {
        pub struct Counter { count: u32 }
        impl Counter {
            pub fn new() -> Counter { Counter { count: 0 } }
            pub fn next(&mut self) -> u32 { self.step(); self.count }
            fn step(&mut self) { self.count += 1; }
        }
        pub trait Doubled { fn doubled(&self) -> i32; }
        impl Doubled for i32 { fn doubled(&self) -> i32 { self * 2 } }
        pub static GREETING: &str = "hello";
    }
    pub use self::parts::{Counter, Doubled as Twice};
    pub use parts::GREETING as WELCOME;
}

mod globs {
    pub mod a { pub fn one() -> i32 { 1 } pub fn shared() -> &'static str { "a" } }
    pub mod b { pub fn two() -> i32 { 2 } pub fn shared() -> &'static str { "b" } }
    // two globs have `shared`, which this names; and an item hides a glob's
    pub use self::a::*;
    pub use self::b::*;
    pub use self::b::shared;
    pub fn two() -> i32 { 22 }
}

#[derive(Debug, Clone, Copy, PartialEq)]
enum Direction { North, South(u8), East { by: i32 } }

mod compass {
    use super::Direction::{self, *};
    pub fn describe(d: Direction) -> i32 {
        match d { North => 0, South(n) => n as i32, East { by } => by }
    }
    pub const START: Direction = North;
}

use facade::{Counter, WELCOME};
use globs::{one, *};
use std::fmt::{self, Display};
use outer::{inner::{self, call}, Both};

struct Celsius(f64);
impl Display for Celsius {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { write!(f, "{:.1}C", self.0) }
}

#[cfg(test)]
mod tests { use super::nothing_here; mod missing_file; }

#[cfg(any(target_endian = "little", target_endian = "big"))]
fn configured() -> &'static str { "configured" }
#[cfg(not(any(target_endian = "little", target_endian = "big")))]
fn configured() -> Missing<{ 3 }> { nonsense(1) }

struct Shrinks { #[cfg(windows)] #[cfg(unix)] never: Missing, always: u8 }

// what blocks declare hides what is around them
const DEPTH: i32 = 0;
fn blocks() -> (i32, i32, i32) {
    let first = { const DEPTH: i32 = 1; DEPTH };
    let second = {
        use self::outer::Both as DEPTH_MAKER;
        fn helper() -> i32 { 2 }
        #[allow(non_snake_case)]
        let made = DEPTH_MAKER(helper());
        made.value
    };
    let third = {
        fn helper() -> i32 { 3 }
        helper()
    };
    (first + DEPTH, second, third)
}

fn generic<T: facade::Twice>(x: T) -> i32 {
    #[derive(Debug)]
    enum Local { A(i32) }
    impl Local { fn get(self) -> i32 { match self { Local::A(x) => x } } }
    Local::A(x.doubled()).get()
}

fn main() {
    println!("{} {:?} {}", inner::call(), outer::inner::levels(), outer::through());
    let both: Both = Both(4);
    println!("{:?} {}", both, call());
    let mut counter = Counter::new();
    counter.next();
    println!("{} {}", counter.next(), WELCOME);
    println!("{} {} {}", one(), two(), shared());
    println!("{} {} {}", compass::describe(compass::START),
             compass::describe(Direction::South(5)),
             compass::describe(Direction::East { by: -3 }));
    println!("{} {} {}", Celsius(21.55), configured(), Shrinks { always: 7 }.always);
    println!("{:?} {}", blocks(), generic(21));
    {
        use facade::Twice as _;
        println!("{}", 8.doubled());
    }
    println!("{}", ::std::cmp::max(3, core::cmp::min(9, 5)));
    println!("{:.3} {:.3}", std::f32::consts::PI, std::f64::consts::E);
    println!("{} {}", shapes::total(), shapes::circle::Circle::unit().area());
    println!("{}", renamed::name());
    if cfg!(all(unix, not(windows))) { println!("unix"); }
    #[cfg(windows)]
    println!("windows");
    println!("{}", match 3u8 { #[cfg(windows)] 3 => "w", #[cfg(not(windows))] 3 => "three", _ => "other" });
}
