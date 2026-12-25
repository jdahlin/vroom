// `impl A` as the result of a trait's function, and associated types with
// lifetimes, without the library
struct Loud(&'static str);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
trait G {
    fn guard(&self, n: &'static str) -> impl Drop;
    fn pick<T>(&self, a: T, b: T) -> impl Into<Option<T>>;
}
struct A;
impl G for A {
    fn guard(&self, n: &'static str) -> impl Drop {
        Loud(n)
    }
    fn pick<T>(&self, a: T, _b: T) -> impl Into<Option<T>> {
        Some(a)
    }
}
fn run<X: G>(x: X) {
    let _a = x.guard("a");
    {
        let _b = x.guard("b");
    }
    x.guard("c");
    let l: Option<Loud> = x.pick(Loud("d"), Loud("e")).into();
    println!("got {}", l.unwrap().0);
}
trait Lend {
    type Item<'a>
    where
        Self: 'a;
    fn next<'a>(&'a mut self) -> Option<Self::Item<'a>>;
}
struct Cells {
    v: [u32; 3],
    at: usize,
}
impl Lend for Cells {
    type Item<'a>
        = &'a mut u32
    where
        Self: 'a;
    fn next(&mut self) -> Option<Self::Item<'_>> {
        if self.at == 3 {
            return None;
        }
        self.at += 1;
        Some(&mut self.v[self.at - 1])
    }
}
struct Count(u32);
impl Lend for Count {
    type Item<'a> = (&'a u32, bool);
    fn next<'a>(&'a mut self) -> Option<(&'a u32, bool)> {
        if self.0 == 0 {
            return None;
        }
        self.0 -= 1;
        Some((&self.0, self.0 == 1))
    }
}
fn each<L, F>(l: &mut L, mut f: F) -> u32
where
    L: Lend,
    F: for<'a> FnMut(L::Item<'a>),
{
    let mut n = 0;
    while let Some(x) = l.next() {
        f(x);
        n += 1;
    }
    n
}
trait Steps {
    fn step(&self) -> impl Fn(u32) -> u32;
    fn twice(&self) -> impl Fn(u32) -> u32 {
        let (a, b) = (self.step(), self.step());
        move |x| b(a(x))
    }
}
struct Add(u32);
impl Steps for Add {
    fn step(&self) -> impl Fn(u32) -> u32 {
        let n = self.0;
        move |x| x + n
    }
}
struct Double;
fn double(x: u32) -> u32 {
    x * 2
}
impl Steps for Double {
    fn step(&self) -> fn(u32) -> u32 {
        double
    }
    fn twice(&self) -> impl Fn(u32) -> u32 + use<> {
        |x| x * 4 + 1
    }
}
fn use_steps<S: Steps>(s: &S) {
    println!("{} {}", s.step()(5), s.twice()(5));
}
// a supertrait's default used from another trait's
trait Named {
    fn name(&self) -> &'static str;
    fn held(&self) -> impl Drop {
        Loud(self.name())
    }
}
trait Holds: Named {
    fn hold(&self) -> impl Drop {
        let first = self.held();
        println!("holds {}", self.name());
        (first, self.held()).1
    }
}
impl Named for A {
    fn name(&self) -> &'static str {
        "A"
    }
}
impl Holds for A {}
impl Named for Double {
    fn name(&self) -> &'static str {
        "Double"
    }
    fn held(&self) -> impl Drop {
        Two(Loud("one"), Loud("two"), 7)
    }
}
struct Two(Loud, Loud, u64);
impl Drop for Two {
    fn drop(&mut self) {
        println!("drop two {}", self.2);
    }
}
impl Holds for Double {}
// an impl for references, whose result is that of the type behind them
impl<T: Named> Named for &T {
    fn name(&self) -> &'static str {
        (**self).name()
    }
    fn held(&self) -> impl Drop {
        (**self).held()
    }
}
impl<T: Holds> Holds for &T {}
fn holds<T: Holds>(x: T) {
    let _last = x.hold();
    println!("end");
}
fn main() {
    holds(A);
    holds(&A);
    holds(&&Double);
    run(A);
    let mut c = Cells {
        v: [1, 2, 3],
        at: 0,
    };
    let n = each(&mut c, |x| *x += 10);
    println!("{n} {} {} {}", c.v[0], c.v[1], c.v[2]);
    each(&mut Count(3), |(n, last)| println!("{n} {last}"));
    use_steps(&Add(3));
    use_steps(&Double);
}
