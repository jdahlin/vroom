/* From 2018 on `use a::b` in a module without an `a` names the crate, whatever
   the root has, and `extern crate a as b;` at the root is known in every
   module. */
/* rust-run-edition: 2018 */
/* rust-run-flags: --extern named=crates/named.rs --extern-edition named=2015 */
extern crate named as other;
extern crate self as myself;

mod named {
    pub fn f() -> u8 {
        9
    }
}
mod user {
    use named::f;
    use other::f as others;
    pub fn g() -> (u8, u8, u8, u8) {
        (f(), ::named::f(), crate::named::f(), others())
    }
    pub fn h() -> u8 {
        other::f() + ::other::f() + myself::named::f()
    }
}

/* (as deep as another crate's #![recursion_limit] does not allow) */
macro_rules! deep {
    () => { 0 };
    ($first:tt $($rest:tt)*) => { 1 + deep!($($rest)*) };
}

fn main() {
    println!("{:?} {}", user::g(), user::h());
    println!("{} {:?}", deep!(a b c d e f g h i j k l m), other::shown::g());
}
