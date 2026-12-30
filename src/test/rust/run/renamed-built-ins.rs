/* rust-run-edition: 2021 */
/* the compiler's own macros by a path or a name that a `use` gives them */
pub mod api {
    pub use core::{concat, format_args, line, module_path, stringify};
    pub use core::{cfg as asks, cfg_select as choose, column as place};
}
macro_rules! log {
    ($($a:tt)+) => {
        println!("{} {} {}", $crate::api::format_args!($($a)+),
                 $crate::api::module_path!().len() > 0, $crate::api::line!())
    };
}
use api::stringify as text;
mod inner {
    macro_rules! line { () => { "its own" } }
    pub fn own() -> &'static str { line!() }
}
api::choose! { unix => { fn chosen() -> u8 { 1 } } _ => { fn chosen() -> u8 { 1 } } }
fn main() {
    log!("{} {}", 1, 2);
    println!("{} {}", api::stringify!(a b), text!(c + d));
    println!("{} {}", api::concat!("a", 1, 'c'), inner::own());
    println!("{} {} {}", api::asks!(any()), api::place!() > 0, chosen());
}
