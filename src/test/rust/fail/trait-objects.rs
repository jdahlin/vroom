/* reference.types.trait-object, reference.items.traits.dyn-compatible */
trait NoSelf {
    fn make() -> u8;
}
trait Generic {
    fn take<A>(&self, a: A);
}
trait NamesSelf {
    fn same(&self, other: Self);
    fn sized(&self) -> Self where Self: Sized;
}
trait Constant {
    const N: u8;
}
trait Copies: Copy {}
trait Pair {
    type A;
    type B;
}
trait Good {
    fn change(&mut self) {}
    fn eat(self) where Self: Sized;
}
impl Good for u8 {
    fn eat(self) {}
}
impl Good for str {
    fn eat(self) where Self: Sized {}
}
trait Eats {
    fn eat_all(self);
}
trait Above: Good {}

fn not_compatible(_: &dyn NoSelf, _: &dyn Generic, _: &dyn NamesSelf) {}
fn nor(_: &dyn Constant, _: &dyn Clone, _: &dyn Copies) {}
fn two(_: &(dyn Good + Above)) {}
fn unbound(_: &dyn Pair<A = u8>) {}
fn eats(e: &dyn Eats) {
    (*e).eat_all();
}
fn sized_only<T: Good>(_: &T) {}
fn uses(g: &dyn Good) {
    g.change();
    g.nothing();
}
fn asks_size(g: &dyn Good) {
    sized_only(g);
}
fn casts(g: *const dyn Good) -> *const [u8] {
    g as *const [u8]
}
fn down(g: &dyn Good) -> &dyn Above {
    g
}
fn calls(_: &dyn Fn(i32) -> i32) {}
fn once(_: &dyn Fn()) {}

fn main() {
    let _: &dyn Good = &'c';
    let _: &dyn Good = "text";
    let _: &mut dyn Good = &1u8;
    let mut numbers = 0..3u8;
    let _: &mut dyn Iterator<Item = i32> = &mut numbers;
    calls(&|a: u8| 1);
    let mut n = 0;
    once(&|| n += 1);
}
