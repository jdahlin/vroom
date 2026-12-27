/* Macros and modules that could be something else when all is read */
mod m {
    macro_rules! line { () => { 1 } }
    macro_rules! own { () => { 1 } }
    pub(crate) use line;
    pub(crate) use own;
    pub mod core { pub mod mem {} }
}
mod n {
    macro_rules! own { () => { 2 } }
    pub(crate) use own;
}
mod globs {
    use crate::m::*;
    use core::mem;
    fn f() -> i32 {
        line!() + own!()
    }
}
mod named {
    use crate::m::line;
    fn f() -> i32 {
        line!()
    }
}
mod expanded {
    macro_rules! make { () => { macro_rules! made { () => { 1 } } } }
    macro_rules! made { () => { 0 } }
    fn f() -> i32 {
        made!()
    }
    make!();
    fn g() -> i32 {
        made!()
    }
    macro_rules! made { () => { 2 } }
    fn h() -> i32 {
        made!()
    }
}
mod textual {
    use crate::n::own;
    fn f() -> i32 {
        macro_rules! own { () => { 1 } }
        own!()
    }
    mod inner {
        macro_rules! own { () => { 1 } }
        fn f() -> i32 {
            use crate::n::own;
            own!()
        }
    }
}
macro_rules! module { () => { mod std { pub mod mem {} } } }
module!();
use std::mem as other;
fn main() {}
