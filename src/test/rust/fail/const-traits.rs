/* reference.const-eval: what a constant calls through a trait is `const` */
#![feature(const_trait_impl, const_closures, auto_traits)]

const trait Show {
    fn show(&self) -> u32;
}
trait Plain {
    fn plain(&self) -> u32;
}
struct Const(u32);
struct Not(u32);
struct Pair<T>(T);
impl const Show for Const {
    fn show(&self) -> u32 { self.0 }
}
impl Show for Not {
    fn show(&self) -> u32 { self.0 }
}
impl Plain for Const {
    fn plain(&self) -> u32 { self.0 }
}
impl<T: [const] Show> const Show for Pair<T> {
    fn show(&self) -> u32 { self.0.show() }
}

const A: u32 = Not(1).show();
const B: u32 = Pair(Not(1)).show();
const C: u32 = Const(1).plain();
const fn by_bound<T: Show>(t: &T) -> u32 {
    t.show()
}
const fn by_own<T: [const] Show>(t: &T) -> u32 {
    t.show()
}
const D: u32 = by_own(&Not(1));
fn always<T: const Show>(t: &T) -> u32 {
    const { size::<T>() }
}
const fn size<T: Show>() -> u32 {
    0
}
fn calls(n: &Not) -> u32 {
    always(n) + by_own(n)
}

/* where it may be written */
struct Holds<T: [const] Show>(T);
fn plain<T: [const] Show>(t: T) {}
fn object(t: &dyn const Show) {}
const fn wrong<T: const Plain>() {}
impl const Plain for Not {
    fn plain(&self) -> u32 { 1 }
}
trait Inner {
    const fn one() {}
}
const auto trait Auto {}
fn closure() {
    let f = const || 1;
}

/* what an impl promises */
const trait Below: [const] Show {}
impl const Below for Not {}
const trait Has {
    type Of: [const] Show;
}
impl const Has for Not {
    type Of = Not;
}
const trait Asks {
    fn ask<T: Show>(t: &T);
}
impl const Asks for Not {
    fn ask<T: [const] Show>(t: &T) {}
}

fn main() {}
