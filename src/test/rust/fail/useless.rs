/* what has no effect: comparisons, drops and macros that nobody uses */
#![deny(unused_comparisons, dropping_references, dropping_copy_types)]
#![deny(forgetting_references, forgetting_copy_types)]
#![deny(unused_macros, unused_macro_rules)]

macro_rules! unused {
    () => {};
}

macro_rules! partly {
    (a) => {
        1
    };
    (b) => {
        2
    };
}

#[macro_export]
macro_rules! exported {
    () => {};
}

macro_rules! _silent {
    () => {};
}

mod inner {
    macro_rules! unused_inside {
        () => {};
    }
}

fn compared(a: u8, b: i8) -> bool {
    a >= 0 || a < 0 || 0 > a || b >= 0 || b > 127 || a <= 255 || a != 0
}

struct Owner(String);

fn main() {
    let owner = Owner(String::new());
    drop(&owner);
    std::mem::forget(&owner);
    drop(partly!(a));
    std::mem::forget(1u8);
    drop(owner.0);
    compared(1, 1);
}
