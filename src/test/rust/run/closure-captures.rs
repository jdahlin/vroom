/* what closures do to the variables they capture
   (reference.types.closure.capture), and closures as fn pointers */
struct P { a: S, b: i32 }
struct S(i32);
fn eat(s: S) -> i32 { s.0 }
struct Machine<'a> { log: &'a mut [i32; 3], n: usize }
impl<'a> Machine<'a> {
    fn run(&mut self) {
        let mut put = |v| { self.log[self.n] = v; self.n += 1; };
        put(1); put(2);
    }
    fn total(&self) -> i32 { let mut t = 0; let mut add = |i: usize| t += self.log[i]; add(0); add(1); t }
}
fn split(p: &mut (i32, i32)) {
    let (x, y) = p;
    let mut f = || { *x += 1; std::mem::swap(x, y); };
    f(); f();
}
fn main() {
    functions();
    let mut p = P { a: S(1), b: 2 };
    let f = || { p.b += 1; p };
    let q = f();
    println!("{}", q.b);
    let g = || { let S(x) = q.a; x };
    println!("{} {}", g(), 1);
    let o = Some(S(4));
    let h = || match o { Some(s) => eat(s), None => 0 };
    println!("{}", h());
    let o = Some(S(5));
    let h = || match &o { Some(s) => s.0, None => 0 };
    println!("{} {}", h(), h());
    let mut l = [0; 3];
    let mut m = Machine { log: &mut l, n: 0 };
    m.run();
    println!("{}", m.total());
    println!("{:?}", l);
    let mut t = (1, 5); split(&mut t); println!("{:?}", t);
    let mut o = Some(1);
    let mut inc = || if let Some(x) = &mut o { *x += 1 };
    inc(); inc();
    let mut inc = || if let Some(ref mut x) = o { *x += 1 };
    inc();
    println!("{:?}", o);
    let fs = [|x: i32| x + 1, |x| x * 2, |x| x - 3];
    let mut v = 5; for f in fs { v = f(v); } println!("{}", v);
    let n = 3; let mk = |a: i32| move |b: i32| a * b + n; println!("{}", mk(2)(5));
    let c = if n > 2 { |x: i32| x } else { |x: i32| -x }; println!("{}", c(4));
    let u = unsafe { let p = &n as *const i32; (|| *p)() }; println!("{}", u);
    let w = (|| { let mut i = 0; while i < 10 { i += 3; if i == 6 { break; } } i })(); println!("{}", w);
    macro_rules! tw { ($f:expr) => { $f($f(2)) } } println!("{}", tw!(|x| x * x + n));
    let r: &dyn_::W = &dyn_::W(|x| x + 1); println!("{}", (r.0)(1));
}
mod dyn_ { pub struct W(pub fn(i32) -> i32); }
fn one(x: i32) -> i32 { x + 1 }
fn two(x: i32) -> i32 { x + 2 }
fn functions() {
    let fs = [one, two, |x| x * 3];
    let mut v = 1;
    for f in fs { v = f(v); }
    println!("{}", v);
    for i in 0..3 {
        let f = match i { 0 => one, 1 => { two } _ => |x| x };
        println!("{}", f(1));
    }
}
