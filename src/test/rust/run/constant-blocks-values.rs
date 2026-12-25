// a const { } is evaluated once in each instance of its function
struct D(u32);
impl Drop for D {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
trait Number {
    const V: u32;
}
struct A;
struct B;
impl Number for A {
    const V: u32 = 1;
}
impl Number for B {
    const V: u32 = 2;
}
fn borrowed<T: Number>() -> &'static u32 {
    let r: &'static u32 = &const {
        let x = T::V * 10;
        x
    };
    r
}
fn both<T: Number>() -> u32 {
    let r = &const {
        let x = (T::V, T::V + 5);
        x
    };
    let y = const {
        let y = T::V + 7;
        y
    };
    y * 100 + r.0 * 10 + r.1
}
const fn empty(n: u32) -> (Option<D>, u32) {
    (None, n)
}
fn main() {
    println!("{} {}", borrowed::<A>(), borrowed::<B>());
    println!("{} {} {}", both::<A>(), both::<B>(), both::<A>());
    for _ in 0..2 {
        let d = const {
            let x = D(3);
            x
        };
        println!("{}", d.0);
        let e = &const {
            let x = (D(4), 1);
            x
        };
        println!("{}", e.1);
        let f = &const { empty(6) };
        println!("{}", f.1);
    }
}
