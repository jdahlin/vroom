/* rust-run-needs: std */
// associated types with lifetimes, and `where` clauses
mod lend {
    trait Lend {
        type Item<'a>
        where
            Self: 'a;
        fn next<'a>(&'a mut self) -> Option<Self::Item<'a>>;
    }
    struct Windows {
        v: Vec<u8>,
        at: usize,
        n: usize,
    }
    impl Lend for Windows {
        type Item<'a>
            = &'a mut [u8]
        where
            Self: 'a;
        fn next(&mut self) -> Option<Self::Item<'_>> {
            let at = self.at;
            self.at += 1;
            self.v.get_mut(at..at + self.n)
        }
    }
    struct Lines {
        s: String,
        left: u32,
    }
    impl Lend for Lines {
        type Item<'a> = (&'a str, u32);
        fn next<'a>(&'a mut self) -> Option<(&'a str, u32)> {
            if self.left == 0 {
                return None;
            }
            self.left -= 1;
            self.s.push('.');
            Some((&self.s, self.left))
        }
    }
    fn count<L: Lend>(mut l: L) -> usize {
        let mut n = 0;
        while let Some(_) = l.next() {
            n += 1;
        }
        n
    }
    fn each<L, F>(l: &mut L, mut f: F)
    where
        L: Lend,
        F: for<'a> FnMut(L::Item<'a>),
    {
        while let Some(x) = l.next() {
            f(x);
        }
    }
    trait Collection {
        type Element: Copy;
        type Iter<'c>: Iterator<Item = &'c Self::Element>
        where
            Self: 'c,
            Self::Element: 'c;
        fn iter(&self) -> Self::Iter<'_>;
    }
    impl<T: Copy> Collection for Vec<T> {
        type Element = T;
        type Iter<'c>
            = std::slice::Iter<'c, T>
        where
            Self: 'c;
        fn iter(&self) -> std::slice::Iter<'_, T> {
            self.as_slice().iter()
        }
    }
    fn total<C: Collection<Element = u32>>(c: &C) -> u32 {
        c.iter().copied().sum()
    }
    pub fn main() {
        let mut w = Windows {
            v: vec![1, 2, 3],
            at: 0,
            n: 2,
        };
        while let Some(s) = w.next() {
            s[1] += s[0];
        }
        println!("{:?}", w.v);
        println!(
            "{} {}",
            count(Windows {
                v: vec![0; 5],
                at: 0,
                n: 3
            }),
            count(Lines {
                s: "a".into(),
                left: 3
            })
        );
        each(
            &mut Lines {
                s: "b".into(),
                left: 2,
            },
            |(s, n)| println!("{s} {n}"),
        );
        println!("{}", total(&vec![1u32, 2, 3]));
    }
}
mod view {
    mod m {
        pub trait T {
            type Out<'a>: std::fmt::Debug
            where
                Self: 'a;
            fn view<'a>(&'a self) -> Self::Out<'a>;
        }
    }
    use self::m::T;
    impl T for String {
        type Out<'a> = &'a str;
        fn view(&self) -> &str {
            &self[1..]
        }
    }
    impl<X: std::fmt::Debug> T for Vec<X> {
        type Out<'b>
            = Option<&'b X>
        where
            X: 'b;
        fn view<'a>(&'a self) -> Option<&'a X> {
            self.last()
        }
    }
    fn d<A: T>(a: &A) -> String
    where
        for<'x> A::Out<'x>: std::fmt::Debug,
    {
        format!("{:?}", a.view())
    }
    pub fn main() {
        println!("{} {}", d(&String::from("abc")), d(&vec![1, 2]));
        let x: <String as T>::Out<'_> = "q";
        println!("{x}");
    }
}
fn main() {
    lend::main();
    view::main();
}
