use std::fmt::Debug;
trait Shape { fn area(&self) -> f64; fn name(&self) -> &'static str { "shape" } fn grow(&mut self, by: f64); fn new() -> Self where Self: Sized; fn twice(&self) -> f64 { self.area() * 2.0 } }
struct Square(f64);
struct Circle { r: f64, tag: u8 }
impl Shape for Square { fn area(&self) -> f64 { self.0 * self.0 } fn grow(&mut self, by: f64) { self.0 += by; } fn new() -> Self { Square(1.0) } }
impl Shape for Circle { fn area(&self) -> f64 { 3.0 * self.r * self.r } fn name(&self) -> &'static str { "circle" } fn grow(&mut self, by: f64) { self.r += by; self.tag += 1; } fn new() -> Self { Circle { r: 1.0, tag: 0 } } }
fn total(shapes: &[&dyn Shape]) -> f64 { let mut t = 0.0; for s in shapes { t += s.area(); } t }
fn grow(s: &mut dyn Shape) { s.grow(1.5); s.grow(0.5) }
trait Named { fn id(&self) -> u32; }
trait Loud: Named { fn shout(&self) -> u32 { self.id() * 10 } }
impl Named for u8 { fn id(&self) -> u32 { *self as u32 } }
impl Loud for u8 {}
impl Named for (u32, u32) { fn id(&self) -> u32 { self.0 + self.1 } }
impl Loud for (u32, u32) { fn shout(&self) -> u32 { self.id() + 1 } }
fn generic<T: Named + ?Sized>(t: &T) -> u32 { t.id() + 1 }
fn upcast(l: &dyn Loud) -> &dyn Named { l }
impl dyn Named { fn own(&self) -> u32 { self.id() + 1000 } }
trait Get<T> { fn get(&self) -> T; }
impl Get<i32> for u8 { fn get(&self) -> i32 { *self as i32 } }
impl Get<bool> for u8 { fn get(&self) -> bool { *self > 3 } }
fn apply(f: &dyn Fn(i32, i32) -> i32, a: i32) -> i32 { f(a, 2) }
fn apply_mut(f: &mut dyn FnMut(i32)) { f(1); f(2); }
fn call<F: Fn(i32) -> i32>(f: F) -> i32 { f(5) }
fn add(a: i32, b: i32) -> i32 { a + b }
struct Holder<'a> { s: &'a dyn Shape, n: i32 }
static TABLE: [&(dyn Named + Sync); 3] = [&1u8, &(2u32, 3u32), &7u8];
const ONE: &dyn Named = &9u8;
fn main() {
    let mut a = Square(2.0);
    let mut c = Circle::new();
    println!("{}", total(&[&a, &c, &Square::new()]));
    grow(&mut a); grow(&mut c);
    println!("{} {} {}", a.0, c.r, c.tag);
    let list: [&dyn Shape; 2] = [&a, &c];
    for s in list.iter() { println!("{} {} {}", s.name(), s.area(), s.twice()); }
    let l: &dyn Loud = &5u8;
    println!("{} {} {} {}", l.id(), l.shout(), generic(l), generic(upcast(l)));
    let l: &dyn Loud = &(5u32, 6u32);
    println!("{} {} {}", l.shout(), upcast(l).own(), Named::id(upcast(l)));
    let g: &dyn Get<i32> = &4u8; let h: &dyn Get<bool> = &4u8;
    println!("{} {}", g.get(), h.get());
    let k = 10;
    println!("{} {} {}", apply(&|a, b| a * b + k, 3), apply(&add, 3), apply(&(add as fn(i32, i32) -> i32), 4));
    let mut sum = 0;
    apply_mut(&mut |x| sum += x * k);
    println!("{}", sum);
    let f: &dyn Fn(i32) -> i32 = &|x| x + k;
    println!("{} {}", call(f), call(&f));
    let h = Holder { s: &c, n: 3 };
    println!("{} {}", h.s.name(), h.n);
    let mut n = 0;
    for t in TABLE.iter() { n = n * 100 + t.id(); }
    println!("{} {}", n, ONE.id());
    let d: &dyn Debug = &(1, "x");
    println!("{:?} {:?}", d, Some(d));
    let p = l as *const dyn Loud;
    println!("{}", unsafe { (*p).id() });
    let o: Option<&dyn Loud> = Some(l);
    if let Some(x) = o { println!("{}", x.shout()); }
    let it: &mut dyn Iterator<Item = i32> = &mut (0..3);
    while let Some(x) = it.next() { println!("it {}", x); }
}
