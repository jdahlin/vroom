/* a trait's function as a value, for an object: the object's own is called,
   not the trait's body nor that of an impl for every type */
trait Gives {
    fn gives(&self) -> i32 {
        1
    }
}
struct Own;
impl Gives for Own {
    fn gives(&self) -> i32 {
        2
    }
}
struct Plain;
impl Gives for Plain {}

trait Sized4 {
    fn size(&self) -> usize;
}
impl<T: ?Sized> Sized4 for T {
    fn size(&self) -> usize {
        if core::mem::size_of::<&T>() == core::mem::size_of::<usize>() { 1 } else { 2 }
    }
}

fn value<T: ?Sized + Gives>() -> fn(&T) -> i32 {
    T::gives
}
fn called<T: ?Sized, F: Fn(&T) -> usize>(f: F, x: &T) -> usize {
    f(x)
}

fn main() {
    let gives: fn(&(dyn Gives + 'static)) -> i32 = Gives::gives;
    assert!(gives(&Own) == 2 && gives(&Plain) == 1);
    assert!(value::<dyn Gives>()(&Own) == 2 && value::<Own>()(&Own) == 2);
    let object: &(dyn Sized4 + 'static) = &7u16;
    assert!(object.size() == 1 && called(Sized4::size, object) == 1);
}
