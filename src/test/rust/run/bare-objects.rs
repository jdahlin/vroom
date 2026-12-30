/* rust-run-edition: 2018 */
#![allow(bare_trait_objects)]
/* trait objects without `dyn`, with more than one bound */
trait A { fn a(&self) -> i32 { 1 } }
trait B<T> { fn b(&self) -> i32 { 2 } }
trait Show { fn show(&self) -> i32; }
impl A for u8 {}
impl B<i32> for u8 {}
impl<'a> Show for A + 'a { fn show(&self) -> i32 { self.a() + 10 } }
impl A + Send { fn c(&self) -> i32 { 3 } }
impl<'a> B<i32> + 'a { fn d(&self) -> i32 { self.b() + 4 } }
type Two = A + Send;
macro_rules! of { ($t:ty) => { fn made(x: &$t) -> i32 { x.a() + 20 } }; }
of!(A + Send);
fn calls(f: &mut (dyn FnMut(&u8, &u8) -> u8 + Send + 'static)) -> u8 { f(&1, &2) }
fn passes<F>(mut f: F) -> u8 where F: FnMut(&u8, &u8) -> u8 + Send + 'static { calls(&mut f) }
fn main() {
    let x: &A = &1u8;
    let y: &(A + Send) = &1u8;
    let z: &(B<i32> + 'static) = &1u8;
    let t: &Two = &2u8;
    println!("{} {} {} {} {}", x.show(), y.c(), z.d(), t.a(), made(y));
    println!("{}", passes(|a, b| a + b * 2));
}
