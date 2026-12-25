/* A crate that others call as they call a module of their own; of 2015, and with
   a module of its own name (names-of-2015.rs, macro-crates.rs). */
#![recursion_limit = "9"]

mod named {
    pub fn f() -> u8 {
        2
    }
    pub static SHARED: u8 = 7;
}
pub mod shown {
    use named::{f, SHARED};
    pub fn g() -> (u8, u8, u8) {
        (f(), ::named::f(), SHARED)
    }
}
pub fn f() -> u8 {
    1
}

#[macro_export]
macro_rules! own {
    () => {
        "named's own"
    };
}
#[macro_export]
macro_rules! first {
    () => {
        "named's first"
    };
}
