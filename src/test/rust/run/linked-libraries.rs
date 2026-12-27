/* #[link] of the libraries that a program has anyway, also written by a macro */
#[link(name = "c")]
unsafe extern "C" {
    fn abs(x: i32) -> i32;
}
macro_rules! library {
    ($(#[$a:meta])* $name:ident) => {
        $(#[$a])*
        unsafe extern "C" {
            fn $name(x: i64) -> i64;
        }
    };
}
library! { #[link(name = "m")] #[allow(dead_code)] labs }

fn main() {
    println!("{} {}", unsafe { abs(-3) }, unsafe { labs(-4) });
}
