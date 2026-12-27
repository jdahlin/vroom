/* rust-run-needs: core */
// type_name writes a type with the paths of its names
use std::any::type_name;
mod inner { pub struct P<T>(pub T); pub trait Q {} pub fn f() {} }
struct Own; enum E { _A }
fn name<T>(_: &T) -> &'static str { type_name::<T>() }
fn main() {
    println!("{} {} {}", type_name::<i32>(), type_name::<&mut [u8; 3]>(), type_name::<Option<&str>>());
    println!("{} {} {}", type_name::<Own>(), type_name::<E>(), type_name::<inner::P<(Own, char)>>());
    println!("{} {}", type_name::<dyn inner::Q>(), type_name::<fn(u8) -> *const bool>());
    println!("{} {}", name(&inner::f), name(&name::<u8>));
    let c = |x: i32| x; println!("{} {}", name(&c), c(1));
}
