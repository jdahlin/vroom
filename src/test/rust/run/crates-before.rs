/* rust-run-flags: --edition=2015 --extern kept=crates/kept.rs --extern-edition kept=2021 */
/* an extern crate's other name is known before its declaration; two lists of
   #[macro_use] are one; pub(in ::a) */
mod before { t::make!(early); pub fn h() -> u32 { t::deep::uno!() } }
mod in15 { pub mod x { pub(in ::in15) fn g() -> u32 { 5 } } pub fn h() -> u32 { x::g() } }
extern crate kept as t;
#[macro_use(one)] #[macro_use(two)] extern crate kept;
fn main() { println!("{} {} {} {} {}", before::early(), before::h(), in15::h(), one!() + two!(), t::again!()); println!("{} {}", t::cuatro!(), t::f()); }
