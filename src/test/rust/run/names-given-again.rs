/* A `use` of the crate's own name that another `use` with a `*` gives: the name
   itself, seen as the first says.  And `alloc`, which is no crate's name before
   an `extern crate` gives it. */
/* rust-run-edition: 2021 */
/* rust-run-needs: newer std */
mod constants {
    pub const VERSION: &str = "1";
}
pub use crate::constants::*;
pub use crate::VERSION;
macro_rules! as_it_is {
    ($($t:tt)*) => { $($t)* };
}
mod boxes {
    as_it_is! { extern crate std as alloc; }
    use alloc::boxed::Box as Own;
    pub fn make() -> Own<u8> {
        Own::new(3)
    }
}
fn main() {
    println!("{} {}", VERSION, boxes::make());
}
