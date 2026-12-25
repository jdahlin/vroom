/* macro-crates.rs: macros that this crate exports, one under another name */
#[macro_export]
macro_rules! first {
    () => {
        "macros's first"
    };
}
#[macro_export]
macro_rules! second {
    () => {
        "macros's second"
    };
}
pub use named::own as renamed;
mod quiet {
    pub use named::own as hidden;
}
use quiet::hidden;
pub fn uses_hidden() -> &'static str {
    hidden!()
}
