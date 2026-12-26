/* reference.const-eval.const-fn: a value that may have a destructor is not
   dropped in a constant */
#![feature(const_trait_impl, const_destruct)]

struct One<T>(T);
impl<T> One<T> {
    const fn into(self) -> T { self.0 }
    const fn get(&self) -> &T { &self.0 }
    const fn new(t: T) -> One<T> { One(t) }
    const fn swap(self, other: One<T>) -> (One<T>, One<T>) { (other, self) }
}
const fn ignores<T>(_: T) {}
const fn passes<T>(x: T) -> T {
    let y = x;
    y
}
const fn copies<T: Copy>(_x: T) {}
const fn by_variant<T>(x: Option<T>) -> Option<T> {
    match x {
        Some(t) => Some(t),
        None => None,
    }
}
const fn replaces<T>(x: &mut T, y: T) {
    *x = y;
}
const fn forever<T>(x: T) -> T {
    loop {}
}

struct Loud;
impl Drop for Loud {
    fn drop(&mut self) {}
}
struct Quiet(Loud);
impl const Drop for Quiet {
    fn drop(&mut self) {}
}

fn main() {}
