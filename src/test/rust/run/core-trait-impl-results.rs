/* rust-run-needs: std */
// a trait's function that returns `impl A`: each impl has its own type for it
mod shelf {
    use std::fmt::{Debug, Display};
    trait Shelf {
        fn items(&self) -> impl Iterator<Item = u32>;
        fn twice(&self) -> impl Iterator<Item = u32> {
            self.items().map(|x| x * 2)
        }
        fn named<T: Display>(&self, t: T) -> impl Display + use<Self, T>;
        fn both(&self) -> (impl Debug, Option<impl Display>);
    }
    struct A(u32);
    struct B {
        v: Vec<u32>,
    }
    impl Shelf for A {
        fn items(&self) -> impl Iterator<Item = u32> {
            let n = self.0;
            (0..n).filter(move |x| x % 2 == n % 2)
        }
        fn named<T: Display>(&self, t: T) -> impl Display + use<T> {
            format!("A{}{t}", self.0)
        }
        fn both(&self) -> (impl Debug, Option<impl Display>) {
            ([self.0], Some('c'))
        }
    }
    impl Shelf for B {
        fn items(&self) -> std::vec::IntoIter<u32> {
            self.v.clone().into_iter()
        }
        fn twice(&self) -> impl Iterator<Item = u32> {
            [7u32].into_iter()
        }
        fn named<T: Display>(&self, _: T) -> &'static str {
            "B"
        }
        fn both(&self) -> (impl Debug, Option<impl Display>) {
            ("b", None::<u8>)
        }
    }
    fn sum<S: Shelf>(s: &S) -> u32 {
        let mut n = 0;
        for x in s.items() {
            n += x;
        }
        n * 1000 + s.twice().sum::<u32>()
    }
    fn show<S: Shelf>(s: &S) {
        let (a, b) = s.both();
        print!("{a:?} ");
        if let Some(b) = b {
            print!("{b} ");
        }
        println!("{} {}", s.named(5), s.named("x"));
    }
    pub fn main() {
        let (a, b) = (A(6), B { v: vec![1, 2] });
        println!("{} {}", sum(&a), sum(&b));
        show(&a);
        show(&b);
        println!("{:?}", a.items().chain(b.items()).collect::<Vec<_>>());
        let v: Vec<u32> = Shelf::twice(&a).collect();
        println!("{v:?}");
    }
}
mod generic {
    trait Tree {
        fn kids(&self) -> impl Iterator<Item = &Self>;
        fn size(&self) -> usize {
            1 + self.kids().map(|k| k.size()).sum::<usize>()
        }
    }
    struct N(Vec<N>);
    impl Tree for N {
        fn kids(&self) -> impl Iterator<Item = &N> {
            self.0.iter()
        }
    }
    trait Make<T> {
        fn make(t: T) -> impl Fn(T) -> T;
    }
    struct Add;
    impl Make<u32> for Add {
        fn make(t: u32) -> impl Fn(u32) -> u32 {
            move |x| x + t
        }
    }
    impl Make<String> for Add {
        fn make(t: String) -> impl Fn(String) -> String {
            move |x| x + &t
        }
    }
    struct W<I>(I);
    trait Go {
        type O;
        fn go(self) -> impl Iterator<Item = Self::O>;
    }
    impl<I: Iterator<Item: Clone>> Go for W<I> {
        type O = (I::Item, I::Item);
        fn go(self) -> impl Iterator<Item = (I::Item, I::Item)> {
            self.0.map(|x| (x.clone(), x))
        }
    }
    struct D(u8);
    impl Drop for D {
        fn drop(&mut self) {
            println!("drop {}", self.0);
        }
    }
    trait Own {
        fn own(&self) -> impl Sized;
    }
    impl Own for D {
        fn own(&self) -> impl Sized {
            D(self.0 + 1)
        }
    }
    fn o(x: &impl Own) {
        let _a = x.own();
        println!("in");
    }
    pub fn main() {
        println!("{}", N(vec![N(vec![]), N(vec![N(vec![])])]).size());
        println!(
            "{} {}",
            <Add as Make<u32>>::make(3)(4),
            Add::make(String::from("b"))("a".into())
        );
        println!("{:?}", W("ab".chars()).go().collect::<Vec<_>>());
        o(&D(1));
    }
}
mod nested {
    use std::fmt::Display;
    fn pairs() -> impl Iterator<Item = impl Display> {
        [1, 2].into_iter()
    }
    fn f() -> impl Fn(u8) -> Box<dyn Fn() -> u8> {
        |x| Box::new(move || x)
    }
    pub fn main() {
        for p in pairs() {
            println!("{p}");
        }
        println!("{}", f()(4)());
    }
}
mod nested_in_trait {
    use std::fmt::Display;
    trait S {
        fn all(&self) -> impl Iterator<Item = impl Display>;
        fn f(&self) -> impl Fn(u32) -> Option<u32>;
    }
    struct A;
    struct B;
    impl S for A {
        fn all(&self) -> impl Iterator<Item = impl Display> {
            ["x", "yy"].into_iter()
        }
        fn f(&self) -> impl Fn(u32) -> Option<u32> {
            |x| x.checked_sub(1)
        }
    }
    impl S for B {
        fn all(&self) -> impl Iterator<Item = u64> {
            [5u64, 6].into_iter()
        }
        fn f(&self) -> impl Fn(u32) -> Option<u32> {
            Some
        }
    }
    fn p(s: &impl S) {
        for x in s.all() {
            print!("{x} ");
        }
        let v: Vec<_> = s.all().collect();
        println!("{} {:?}", v.len(), s.f()(0));
    }
    pub fn main() {
        p(&A);
        p(&B);
        for x in A.all().zip(B.all()) {
            println!("{} {}", x.0, x.1);
        }
    }
}
fn main() {
    shelf::main();
    generic::main();
    nested::main();
    nested_in_trait::main();
}
