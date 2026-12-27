/* `dyn A + Send` is another type than `dyn A`, which becomes one only by a
   coercion that leaves Send out */
#![feature(trait_alias, extern_types)]
trait A {}
trait Sent: Send {}
struct Pointer(*const u8);
impl A for Pointer {}
impl A for u8 {}

fn send<T: Send + ?Sized>(_: &T) {}
fn boxed(_: &'static (dyn A + Send)) {}

fn adds(x: &'static (dyn A), y: &'static (dyn A + Sync), z: &'static (dyn A + Send + Sync)) {
    boxed(x);
    boxed(y);
    boxed(z);
}
fn has(x: &dyn A, y: &(dyn A + Send), z: &dyn Sent) {
    send(x);
    send(y);
    send(z);
}
fn makes() {
    let _: &(dyn A + Send) = &1u8;
    let _: &(dyn A + Send) = &Pointer(&0);
}
fn inside(x: Option<&(dyn A + Send)>) -> Option<&dyn A> {
    x
}
fn cast(x: *const dyn A, y: *const (dyn A + Send)) {
    let _ = x as *const (dyn A + Send);
    let _ = y as *const dyn A;
}

/* each may have its own */
trait Name {
    fn name(&self);
}
impl Name for dyn A {
    fn name(&self) {}
}
impl Name for dyn A + Send {
    fn name(&self) {}
}
impl Name for dyn Send + A {
    fn name(&self) {}
}

/* one trait that is not auto, by whatever name */
trait B {}
trait Both = B + Send;
type One = dyn Both + Sync;
type Two = dyn A + Both;

unsafe extern "C" {
    type Foreign;
}
fn foreign(x: &Foreign) {
    send(x);
}

fn main() {}
