/* closures (reference.expressions.closure, .types.closure) and `impl Trait`
   (.types.impl-trait) */
fn size_of_val<T>(_: &T) -> usize {
    std::mem::size_of::<T>()
}

fn apply<F: Fn(i32) -> i32>(f: F, x: i32) -> i32 {
    f(x)
}
fn apply_twice(f: impl Fn(i32) -> i32, x: i32) -> i32 {
    f(f(x))
}
fn repeat<F>(n: u32, mut f: F)
where
    F: FnMut(u32),
{
    for i in 0..n {
        f(i);
    }
}
fn once<T, F: FnOnce() -> T>(f: F) -> T {
    f()
}
fn by_reference(f: &dyn_free::Adder, x: i32) -> i32 {
    f.add(x)
}
mod dyn_free {
    pub struct Adder(pub i32);
    impl Adder {
        pub fn add(&self, x: i32) -> i32 {
            self.0 + x
        }
    }
}
fn adder(n: i32) -> impl Fn(i32) -> i32 {
    move |x| x + n
}
fn compose<A, B, C>(f: impl Fn(A) -> B, g: impl Fn(B) -> C) -> impl Fn(A) -> C {
    move |x| g(f(x))
}
fn counter() -> impl FnMut() -> u32 {
    let mut n = 0;
    move || {
        n += 1;
        n
    }
}
fn call_pointer(f: fn(i32) -> i32, x: i32) -> i32 {
    f(x)
}
fn through(f: &impl Fn(i32) -> i32) -> i32 {
    f(10) + apply(f, 1)
}
fn change(f: &mut impl FnMut(i32)) {
    f(1);
    f(2);
    repeat(2, |i| f(i as i32 * 100));
}
struct Point {
    x: i32,
    y: i32,
}
struct NoCopy(String2);
struct String2 {
    text: &'static str,
}
struct Holder<F: Fn(i32) -> i32> {
    f: F,
    base: i32,
}
impl<F: Fn(i32) -> i32> Holder<F> {
    fn get(&self) -> i32 {
        (self.f)(self.base)
    }
}
struct Lazy<F> {
    made: Option<i64>,
    f: F,
}
impl<F: Fn() -> i64> Lazy<F> {
    fn get(&mut self) -> i64 {
        match self.made {
            Some(v) => v,
            None => {
                let v = (self.f)();
                self.made = Some(v);
                v
            }
        }
    }
}
fn divide(a: i32, b: i32) -> Option<i32> {
    if b == 0 {
        None
    } else {
        Some(a / b)
    }
}
fn generic<T: Copy + PartialOrd>(items: &[T], limit: T) -> usize {
    let over = |x: &T| *x > limit;
    let mut n = 0;
    for i in items {
        if over(i) {
            n += 1;
        }
    }
    n
}
fn mapped<T, U>(o: Option<T>, f: impl FnOnce(T) -> U) -> Option<U> {
    match o {
        Some(v) => Some(f(v)),
        None => None,
    }
}
static TWICE: fn(i32) -> i32 = |x| x * 2;
const HALVE: fn(i32) -> i32 = |x| x / 2;

fn factorial(n: u64) -> u64 {
    let go = |m: u64| if m == 0 { 1 } else { m * factorial(m - 1) };
    go(n)
}

fn main() {
    println!("{}", apply(|x| x + 1, 41));
    let k = 10;
    println!("{}", apply(|x| x * k, 5));
    println!("{}", apply_twice(|x| x * k, 5));
    let mut sum = 0;
    repeat(5, |i| sum += i);
    println!("sum {}", sum);
    let mut a = [0u32; 6];
    repeat(6, |i| a[i as usize] = i * i);
    println!("{:?}", a);
    let owned = NoCopy(String2 { text: "moved" });
    println!("{}", once(move || owned.0.text));
    let owned = NoCopy(String2 { text: "taken" });
    let take = || {
        let o = owned;
        o.0.text
    };
    println!("{}", take());
    println!("{}", adder(3)(4));
    let add5 = adder(5);
    println!("{} {}", add5(1), add5(2));
    let c = compose(adder(1), |x| x as f64 / 2.0);
    println!("{}", c(4));
    let mut count = counter();
    count();
    count();
    println!("{}", count());
    println!("{} {} {}", call_pointer(|x| x - 1, 1), TWICE(21), HALVE(21));
    println!("{}", through(&|x| x + k));
    let mut total = 0;
    change(&mut |x| total += x);
    println!("total {}", total);
    let mut p = Point { x: 1, y: 2 };
    let mut shift = |dx, dy| {
        p.x += dx;
        p.y += dy;
    };
    shift(10, 20);
    shift(1, 1);
    println!("{} {}", p.x, p.y);
    println!("{}", Holder { f: |x| x + k, base: 7 }.get());
    let mut lazy = Lazy { made: None, f: || 1i64 << 40 };
    println!("{} {}", lazy.get(), lazy.get());
    let attempt = |a, b, c| {
        let q = divide(a, b)?;
        divide(q, c)
    };
    println!("{:?} {:?} {:?}", attempt(100, 5, 2), attempt(1, 0, 2), attempt(1, 1, 0));
    println!("{} {}", generic(&[1, 5, 9], 4), generic(&[0.5, 2.5], 1.0));
    println!("{:?}", mapped(Some(3), |x| (x, x as f32 + 0.5)));
    println!("{}", factorial(10));
    /* sizes: by reference, by value, nothing */
    let (one, two) = (1u8, 2u16);
    let by_reference = || one as u16 + two;
    let by_value = move || one as u16 + two;
    let none = || 1;
    println!("{} {} {}", size_of_val(&by_reference), size_of_val(&by_value), size_of_val(&none));
    println!("{} {} {}", by_reference(), by_value(), none());
    /* a copy of one with its own state */
    let mut n = 0;
    let mut next = move || {
        n += 1;
        n
    };
    let mut other = next;
    next();
    next();
    println!("{} {} {}", next(), other(), n);
    /* one in another */
    let outer = |x: i32| {
        let inner = |y: i32| x * y + k;
        inner(2) + inner(3)
    };
    println!("{}", outer(4));
    let mut log = [0; 4];
    let mut at = 0;
    let mut push = |v| {
        let mut one = |w| {
            log[at] = w;
            at += 1;
        };
        one(v);
        one(v + 1);
    };
    push(5);
    push(8);
    println!("{:?} {}", log, at);
    let (f, g) = (|(a, b): (i32, i32)| a - b, |&x: &i32| x);
    println!("{} {}", f((9, 4)), g(&3));
    let early = |x: i32| -> i32 {
        for i in 0.. {
            if i * i > x {
                return i;
            }
        }
        0
    };
    println!("{}", early(50));
    println!("{}", by_reference_of(&dyn_free::Adder(2)));
    let stop = |m: &str| -> ! { panic!("{}", m) };
    if sum == 0 {
        stop("no");
    }
    let r = &mut total;
    let mut bump = || *r += 1;
    bump();
    bump();
    println!("{}", total);
}
fn by_reference_of(a: &dyn_free::Adder) -> i32 {
    let f = |x| by_reference(a, x);
    f(1) + f(2)
}
