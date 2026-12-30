/* `const unsafe trait` and `const unsafe impl` are const, and what a cfg leaves
   out ends at the brace of a `const impl`; an arm of cfg_select! is one
   expression, with the commas of its generics; documentation in the body of a
   `macro` with parameters; an enum of one variant whose number is the size of
   the enum. */
#![feature(const_trait_impl, decl_macro, impl_restriction)]
#![allow(dead_code)]

const unsafe trait Counted {
    fn count(&self) -> u32;
}
struct Three;
const unsafe impl Counted for Three {
    fn count(&self) -> u32 { 3 }
}
const fn twice<T: [const] Counted>(of: &T) -> u32 { of.count() * 2 }
const SIX: u32 = twice(&Three);

#[cfg(false)]
const impl Missing for Three {
    fn missing(&self) {}
}
macro_rules! seen { () => { "seen" } }

impl(self) const trait Closed {
    fn close(&self) -> u32 { 1 }
}
const impl Closed for Three {}
const ONE: u32 = Three.close();

fn both<A: Default, B: Default>(a: A, _: B) -> A { a }
fn chosen() -> i32 {
    cfg_select! {
        target_pointer_width = "64" => both::<i32, u8>(64, 1),
        _ => both::<i32, u8>(32, 1),
    }
}

macro documented($name:ident) {
    /// what it returns
    fn $name() -> &'static str { "documented" }
}
documented!(named);

enum Sized1 { Only = std::mem::size_of::<Sized1>() as isize + 7 }

fn main() {
    println!("{SIX} {ONE} {} {} {}", seen!(), chosen(), named());
    println!("{} {}", std::mem::size_of::<Sized1>(), Sized1::Only as i32);
}
