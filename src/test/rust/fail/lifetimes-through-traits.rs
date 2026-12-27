/* The lifetimes in what goes through a trait: a call of a `F: Fn(A) -> B` or a
   `dyn Fn(A) -> B`, a `dyn A` as one of A's supertraits, an associated type with
   a lifetime of its own, an impl for some lifetimes only, and what a type that is
   written asks for */

fn takes_static<F: Fn(&'static u8)>(f: F, x: &u8) {
    f(x)
}
fn object_takes_static(f: &dyn Fn(&'static u8), x: &u8) {
    f(x)
}
fn gives_static<F: FnMut(&u8) -> &'static u8>(mut f: F, x: &u8) -> &'static u8 {
    f(x)
}
fn gives_same<F: FnMut(&u8) -> &u8>(mut f: F, x: &u8) -> &'static u8 {
    f(x)
}
fn gives_one<'a, F: FnOnce(&u8) -> &'a u8>(f: F, x: &u8) -> &'a u8 {
    f(x)
}
fn takes_two(f: impl Fn(&u8, &u8), x: &u8) {
    let y = 1;
    f(x, &y)
}
fn takes_one<'a, F>(f: F, x: &'a u8, y: &u8)
where
    F: Fn(&'a u8) -> &'a u8,
{
    f(x);
    f(y);
    let l = 1;
    f(&l);
}

trait Gives<'a> {
    fn give(&self) -> &'a u8;
}
trait Uses<A, B> {
    fn use_both(&self, a: A, b: B);
}
trait Middle<T>: for<'x> Uses<&'x u8, T> + Gives<'static> {}
trait Top<'q>: Middle<&'q u8> {}

fn upcast<'a>(x: &dyn Top<'a>, own: &u8, long: &'a u8) -> &'static u8 {
    x.use_both(own, long);
    let y: &dyn for<'x> Uses<&'x u8, &'a u8> = x;
    y.use_both(own, long);
    let z = x as &dyn Gives;
    z.give()
}
fn upcast_wrong<'a, 'b>(x: &dyn Top<'a>, own: &'b u8) {
    x.use_both(own, own);
}
fn upcast_as_other<'a, 'b>(x: &dyn Top<'a>) {
    let _y: &dyn Middle<&'b u8> = x;
}

trait Lends {
    type Item<'a>
    where
        Self: 'a;
    fn next<'a>(&'a mut self) -> Self::Item<'a>;
}
struct Window<'s>(&'s mut [u8]);
impl<'s> Lends for Window<'s> {
    type Item<'a>
        = &'a mut [u8]
    where
        Self: 'a;
    fn next<'a>(&'a mut self) -> &'a mut [u8] {
        &mut *self.0
    }
}
fn lent<'s>(w: &mut Window<'s>) -> usize {
    let first = w.next().len();
    first + w.next().len()
}
fn lent_for_good<'s>(w: &mut Window<'s>) -> &'s mut [u8] {
    w.next()
}
fn lent_by_any<T: for<'a> Lends<Item<'a> = &'a mut [u8]>>(
    t: &mut T,
) -> &'static mut [u8] {
    t.next()
}

struct Some<'a>(&'a u8);
impl<'a> Clone for Some<'a> {
    fn clone(&self) -> Self {
        Some(self.0)
    }
}
impl Copy for Some<'static> {}
fn copied<'a>(c: Some<'a>) {
    let _d = c;
}
fn copied_static<'a>(c: Some<'static>) -> Some<'a> {
    let _d = c;
    c
}

trait Has {
    type Type;
}
impl Has for &'static u16 {
    type Type = u8;
}
fn written_path<'a, 'b>() {
    let _x = None::<&'a &'b u8>;
}
fn written<'a>() {
    let _y: <&'static u16 as Has>::Type = 1;
    let _z: <&'a u16 as Has>::Type = 1;
}

fn main() {}
