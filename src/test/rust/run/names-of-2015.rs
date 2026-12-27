/* Until 2018 `use a::b` and `::a::b` begin at the crate's root, and only what
   that does not have is a crate; `a::b` elsewhere is the crate. */
/* rust-run-edition: 2015 */
/* rust-run-flags: --extern named=crates/named.rs */
extern crate named as other;

mod named {
    pub fn f() -> u8 {
        9
    }
}
mod user {
    use named::f;
    use other::f as others;
    pub fn g() -> (u8, u8, u8, u8) {
        (f(), ::named::f(), named::f(), others())
    }
    pub fn h() -> u8 {
        other::f() + ::other::f()
    }
}

/* a name that the root has by a `use` of its own */
mod inner {
    pub mod crate_like {
        pub fn f() -> u8 {
            5
        }
    }
}
use inner::crate_like;
mod late {
    use crate_like::f;
    pub fn g() -> u8 {
        f()
    }
}

/* what the root has is no other module's without a `use` */
fn drop(_: u8) {
    println!("the root's drop");
}
struct Loud;
impl Drop for Loud {
    fn drop(&mut self) {
        println!("Loud's drop");
    }
}
mod quiet {
    pub fn g(l: super::Loud) {
        drop(l)
    }
}

mod x {
    pub mod late {
        pub(in x) fn g() -> u8 {
            4
        }
    }
    use late::g;
    pub fn h() -> u8 {
        g() + self::late::g()
    }
}

fn main() {
    println!("{:?} {} {}", user::g(), user::h(), late::g());
    quiet::g(Loud);
    drop(1);
    println!("{} {:?}", x::h(), other::shown::g());
}
