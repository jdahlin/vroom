/* A type alias that is an opaque type: the functions that say which it is, a
   static of it, and an associated type. */
/* rust-run-needs: newer std */
#![feature(type_alias_impl_trait, impl_trait_in_assoc_type)]
use std::fmt::Debug;
type Foo = impl Debug;
#[define_opaque(Foo)] fn foo() -> Foo { 22_u32 }
type Pair<T: Copy + std::ops::Add<Output = T>> = (impl Debug, impl Fn(T) -> T);
#[define_opaque(Pair)] fn pair<U: Copy + std::ops::Add<Output = U>>(u: U) -> Pair<U> { ("a", move |x| x + u) }
struct W { f: Foo }
#[define_opaque(Foo)] fn w() -> W { W { f: 7_u32 } }
struct S(Vec<u8>);
impl IntoIterator for S { type Item = u16; type IntoIter = impl Iterator<Item = u16>; fn into_iter(self) -> Self::IntoIter { self.0.into_iter().map(|x| x as u16 * 2) } }
mod h { pub type L = impl FnOnce() -> String; #[define_opaque(L)] pub fn l(s: String) -> L { move || s + "!" } }
struct Z(std::sync::LazyLock<String, h::L>);
fn main() {
    println!("{:?} {:?} {}", foo(), w().f, std::mem::size_of::<Foo>());
    let (a, f) = pair(3u8); println!("{:?} {}", a, f(4));
    for x in S(vec![1, 2]) { println!("{x}"); }
    let z = Z(std::sync::LazyLock::new(h::l("hi".to_string()))); println!("{}", *z.0);
}
