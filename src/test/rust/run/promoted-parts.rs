/* rust-run-needs: core */
/* rust-run-edition: 2021 */
/* reference.destructors.scope.const-promotion: a type may have a destructor or
   a cell, and the value has none; a block that is a constant alone */
struct D(u32);
impl Drop for D {
    fn drop(&mut self) {
        println!("drop");
    }
}
const K: u32 = 4;
fn first() -> &'static (Option<D>, u32) {
    &((None::<D>, 4).0, 7)
}
fn a() -> &'static u32 {
    &((None::<D>, 4).1)
}
fn a2() -> &'static (u32, u32) {
    &(((None::<D>, 4).1, 7))
}
fn b() -> &'static u32 {
    &{ K }
}
fn c() -> &'static u32 {
    &unsafe { 5 }
}
fn i() -> &'static u32 {
    &(1 / 2)
}
fn j() -> &'static Option<D> {
    &None
}
fn k() -> &'static (Option<D>, u32) {
    &(None, 7)
}
const O: Option<std::cell::Cell<u32>> = None;
fn o() -> &'static Option<std::cell::Cell<u32>> {
    &O
}
const P: Option<D> = None;
fn p() -> &'static Option<D> {
    &P
}
fn r() -> &'static [Option<D>; 2] {
    &[None, None]
}
fn s() -> &'static u32 {
    &[1, 2, 3][1]
}
fn v() -> &'static usize {
    &std::mem::size_of::<u32>()
}
fn y() -> &'static dyn Fn() -> u32 {
    &|| 9
}
fn g<T>() -> &'static Option<T> {
    &None
}
fn h<T>() -> &'static usize {
    &{ std::mem::size_of::<T>() }
}
fn main() {
    let one = first();
    let x = (
        a(),
        a2(),
        b(),
        c(),
        i(),
        j().is_none(),
        k().1,
        o(),
        p().is_none(),
        r().len(),
        s(),
    );
    let y = (v(), y()(), g::<D>().is_none(), h::<u16>());
    let big = [7u64; 400];
    print!("{}\n", big.iter().sum::<u64>());
    println!("{:?} {:?}", x, y);
    println!("{} {}", one.0.is_none(), one.1);
}
