/* crates-before.rs: macros that get out of this crate, and one that does not */
#[macro_export] macro_rules! one { () => { 1 } }
#[macro_export] macro_rules! two { () => { 2 } }
#[macro_export] macro_rules! three { () => { 3 } }
#[macro_export] macro_rules! make { ($n:ident) => { pub fn $n() -> u32 { 7 } } }
mod inner { macro_rules! kept { () => { 9 } } pub(crate) use kept; pub use three as again; 
  #[macro_export] macro_rules! four { () => { 4 } } pub use four as cuatro; }
pub use inner::*;
pub fn f() -> u32 { kept!() }
pub mod deep { pub use one as uno; }
pub static NAME: u32 = 5;
