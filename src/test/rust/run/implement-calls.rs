/* The Fn traits implemented by hand, with "rust-call" functions, and called as
   methods: a struct that is called with different numbers of arguments. */
/* rust-run-needs: newer std */
#![feature(fn_traits, unboxed_closures)]

struct Add(i32);

impl FnOnce<(i32,)> for Add {
    type Output = i32;
    extern "rust-call" fn call_once(self, a: (i32,)) -> i32 {
        self.0 + a.0
    }
}

struct Shape;

impl FnOnce<(u32,)> for Shape {
    type Output = u32;
    extern "rust-call" fn call_once(mut self, a: (u32,)) -> u32 {
        self.call_mut(a)
    }
}
impl FnMut<(u32,)> for Shape {
    extern "rust-call" fn call_mut(&mut self, a: (u32,)) -> u32 {
        self.call(a)
    }
}
impl Fn<(u32,)> for Shape {
    extern "rust-call" fn call(&self, (side,): (u32,)) -> u32 {
        side * side
    }
}
impl FnOnce<(u32, u32)> for Shape {
    type Output = String;
    extern "rust-call" fn call_once(self, (width, height): (u32, u32)) -> String {
        format!("{width} by {height}")
    }
}

fn twice(f: impl Fn(u32) -> u32, n: u32) -> u32 {
    f(f(n))
}

fn main() {
    println!("{}", Add(3)(4));
    println!("{}", Add(3).call_once((5,)));
    println!("{}", FnOnce::call_once(Add(3), (6,)));
    println!("{} {}", Shape(5), Shape(5, 6));
    println!("{}", twice(Shape, 3));
    println!("{}", twice(&Shape, 2));
    println!("{}", (|x: i32, y: i32| x - y).call((9, 4)));
    let boxed: Box<dyn Fn(u32) -> u32> = Box::new(Shape);
    println!("{}", boxed(8));
}
