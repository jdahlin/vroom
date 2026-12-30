// Members and functions by a macro that the file has only later, and a
// module's own `#![macro_use]`.
struct A(i32);
mod user {
    use super::*;
    use crate::later_macro;
    impl A {
        later_macro!(get, 0);
    }
    pub fn x() -> i32 {
        later_macro!()
    }
}
mod def {
    #[macro_export]
    macro_rules! later_macro {
        ($n:ident, $i:tt) => {
            pub fn $n(&self) -> i32 {
                self.$i
            }
        };
        () => {
            8
        };
    }
}
mod call {
    #![macro_use]
    macro_rules! three {
        () => {
            3
        };
    }
}
fn main() {
    println!("{} {} {}", A(7).get(), user::x(), three!());
}
