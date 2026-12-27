/* names through `use`, #[path] and cfg */
mod both {
    #[allow(dead_code)]
    fn item() -> i32 {
        1
    }
    pub mod item {
        pub fn f() -> i32 {
            2
        }
    }
    pub struct Pair(i32, pub i32);
    impl Pair {
        pub fn new() -> Pair {
            Pair(3, 4)
        }
        fn twice(&self) -> i32 {
            self.0
        }
        pub fn once(&self) -> i32 {
            self.twice()
        }
    }
}
/* only what may be named here */
use both::item;
use both::Pair;
fn item() -> i32 {
    5
}
#[allow(non_snake_case)]
fn Pair() -> i32 {
    6
}

trait Twice {
    fn twice(&self) -> i32;
}
impl Twice for Pair {
    fn twice(&self) -> i32 {
        self.1 * 2
    }
}

/* a variant is a type's name too, which an item of the module hides */
struct Circle {
    r: i32,
}
enum Shape {
    Circle(Circle),
    Square { side: i32 },
}
use Shape::*;
fn area(s: Shape) -> i32 {
    match s {
        Circle(Circle { r }) => r * r * 3,
        Square { side } => side * side,
    }
}

#[path = "module-names/deep"]
mod placed {
    pub mod inner;
}
mod gone {
    #![cfg(any())]
    pub fn missing() -> Unknown {}
}
mod gone {
    #![cfg(all())]
    pub fn here() -> i32 {
        8
    }
}

#[cfg_attr(all(), derive(Debug, Clone), allow(dead_code))]
#[cfg_attr(any(), derive(Missing), inline(never), repr(u8))]
struct Shown {
    a: i32,
}

fn target() -> i32 {
    #[cfg(target_pointer_width = "64")]
    {
        1
    }
    #[cfg(not(target_pointer_width = "64"))]
    {
        2
    }
}
fn feature() -> bool {
    cfg!(any(
        all(target_arch = "x86_64", target_feature = "sse2"),
        all(target_arch = "aarch64", target_feature = "neon")
    ))
}

macro_rules! module {
    ($($body:tt)*) => { mod made { $($body)* } };
}
module! {
    pub fn f() -> i32 { 9 }
}
macro_rules! uses {
    () => {
        use $crate::made::f as made_f;
    };
}
uses!();

fn main() {
    println!("{} {}", item(), item::f());
    println!("{} {} {}", Pair(), Pair::new().once(), Pair::new().twice());
    println!("{} {}", area(Circle(Circle { r: 4 })), area(Square { side: 3 }));
    println!("{} {}", placed::inner::f(), gone::here());
    println!("{:?} {} {}", Shown { a: 1 }.clone(), target(), feature());
    println!("{}", made_f());
}
