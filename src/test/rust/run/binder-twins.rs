/* rust-run-edition: 2021 */
#![allow(coherence_leak_check)]
/* impls for types that differ in a `for<'a>` only, as wasm-bindgen has them:
   what else the impls ask for says which is meant */
trait Owned { fn make() -> Self; }
trait Lent { fn lend() -> &'static Self; }
impl Owned for u8 { fn make() -> u8 { 3 } }
impl Lent for u16 { fn lend() -> &'static u16 { &5 } }
trait Call { fn go(&self) -> u32; }
impl<'a, 'b, A: Owned, R: Number> Call for &'a (dyn Fn(A) -> R + 'b) {
    fn go(&self) -> u32 { 100 + self(A::make()).number() }
}
impl<'a, 'b, A: Lent + 'static, R: Number> Call for &'a (dyn for<'x> Fn(&'x A) -> R + 'b) {
    fn go(&self) -> u32 { 200 + self(A::lend()).number() }
}
trait Number { fn number(self) -> u32; }
impl Number for u8 { fn number(self) -> u32 { self as u32 } }
impl Number for u16 { fn number(self) -> u32 { self as u32 } }
trait Name { const N: u8; }
impl Name for for<'a, 'b> fn(&'a u8, &'b u8) { const N: u8 = 1; }
impl Name for for<'a> fn(&'a u8, &'a u8) { const N: u8 = 2; }
impl Name for fn(u8) { const N: u8 = 3; }
fn name<T: Name>(_: T) -> u8 { T::N }
fn one(_: u8) {}
fn main() {
    let f: &dyn Fn(u8) -> u8 = &|x| x + 1;
    let g: &dyn Fn(&u16) -> u16 = &|x| *x + 1;
    println!("{} {} {}", f.go(), g.go(), name(one as fn(u8)));
}
