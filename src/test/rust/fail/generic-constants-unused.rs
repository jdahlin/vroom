/* The value of a generic impl's or a trait's constant is checked though nothing
   uses it */
struct W<T>(T);

impl<T> W<T> {
    const K: u8 = "a";
    const SIZE: usize = std::mem::size_of::<T>();
}

trait A {
    const X: u8 = "b";
    const Y: u8;
    const Z: u8 = Self::Y + 1;
}

impl<T> A for W<T> {
    const Y: u8 = false;
}

fn main() {}
