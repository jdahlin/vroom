/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// Closures, trait objects and what they borrow.
#![allow(dead_code, unused)]
mod error_source {
    use std::error::Error;
    struct S {
        source: Option<Box<dyn Error + Send + Sync>>,
    }
    impl S {
        fn source(&self) -> Option<&(dyn Error + 'static)> {
            self.source.as_ref().map(|e| e.as_ref() as _)
        }
    }
    unsafe extern "C" fn h(a: *mut u8, b: i32) -> i32 {
        let _ = a;
        b
    }
    fn set(f: Option<unsafe extern "C" fn(*mut u8, i32) -> i32>) -> i32 {
        f.map_or(0, |f| unsafe { f(std::ptr::null_mut(), 4) })
    }
    struct N<const O: u32>;
    impl<const O: u32> N<O> {
        fn new() -> u32 {
            O
        }
    }
    const T: i32 = 77;
    pub fn main() {
        let s = S {
            source: Some("x".into()),
        };
        println!("{}", s.source().unwrap());
        println!(
            "{} {}",
            set(Some(1).as_ref().map(|_| h as _)),
            N::<{ T as _ }>::new()
        );
    }
}
mod boxed_shorter {
    struct A<T: ?Sized>(T);
    impl<'a> A<dyn Fn() -> i32 + 'a> {
        fn f<'b>(&'b self, o: Option<&'b A<dyn Fn() -> i32 + 'b>>) -> E<'b> {
            E { a: self, o }
        }
    }
    struct E<'a> {
        a: &'a A<dyn Fn() -> i32 + 'a>,
        o: Option<&'a A<dyn Fn() -> i32 + 'a>>,
    }
    pub fn main() {
        let k = 3;
        let a = A(move || k);
        let r: &A<dyn Fn() -> i32> = &a;
        println!("{} {}", (r.f(None).a.0)(), r.f(Some(r)).o.is_some());
    }
}
mod grouped {
    use std::cell::{Cell, RefCell};
    use std::fmt::Debug;
    #[derive(Clone)]
    struct Gi<K, I: Iterator, F> {
        k: F,
        i: I,
        e: Option<I::Item>,
        x: Option<K>,
    }
    impl<K, I: Iterator, F> Debug for Gi<K, I, F>
    where
        K: Debug,
        I: Iterator + Debug,
        I::Item: Debug,
        F: Debug,
    {
        fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
            write!(f, "{:?} {:?} {:?}", self.k, self.e, self.x)
        }
    }
    struct Ic<I>
    where
        I: Iterator,
    {
        inner: RefCell<Gi<usize, I, u8>>,
        index: Cell<usize>,
    }
    impl<I> Debug for Ic<I>
    where
        I: Iterator + Debug,
        I::Item: Debug,
    {
        fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
            f.debug_struct("Ic")
                .field("inner", &self.inner)
                .field("index", &self.index)
                .finish()
        }
    }
    #[derive(Debug)]
    struct Ch<'a, I>
    where
        I: Iterator + 'a,
        I::Item: 'a,
    {
        p: &'a Ic<I>,
        first: Option<I::Item>,
    }
    pub fn main() {
        let a = [1, 2];
        let c = Ic {
            inner: RefCell::new(Gi {
                k: 1,
                i: a.iter(),
                e: None,
                x: None,
            }),
            index: Cell::new(2),
        };
        println!(
            "{:?}",
            Ch {
                p: &c,
                first: a.iter().next()
            }
        );
    }
}
mod entries {
    use std::cell::{Cell, RefCell};
    use std::marker::PhantomData;
    trait Re {
        fn r(&mut self) -> i32;
    }
    impl Re for i32 {
        fn r(&mut self) -> i32 {
            *self += 1;
            *self
        }
    }
    trait Sk {}
    trait SR: Re + Sk {}
    impl Sk for i32 {}
    impl SR for i32 {}
    struct In<R: ?Sized> {
        p: Cell<u32>,
        o: RefCell<R>,
    }
    struct Ar<R: ?Sized + Re> {
        i: In<R>,
    }
    struct E<'a, R: 'a + Re> {
        f: F<'a>,
        _i: PhantomData<&'a Ar<R>>,
    }
    struct F<'a> {
        a: &'a Ar<dyn Re + 'a>,
        s: Option<&'a Ar<dyn SR + 'a>>,
    }
    impl<R: Re> Ar<R> {
        fn en(&mut self) -> E<'_, R> {
            let me: &mut Ar<dyn Re> = self;
            E {
                f: me._e(None),
                _i: PhantomData,
            }
        }
    }
    impl Ar<dyn Re + '_> {
        fn _e<'a>(&'a self, s: Option<&'a Ar<dyn SR + 'a>>) -> F<'a> {
            self.i.p.set(4);
            F { a: self, s }
        }
    }
    pub fn main() {
        let mut a = Ar {
            i: In {
                p: Cell::new(1),
                o: RefCell::new(3),
            },
        };
        let e = a.en();
        println!(
            "{} {} {}",
            e.f.a.i.o.borrow_mut().r(),
            e.f.s.is_some(),
            e.f.a.i.p.get()
        );
    }
}
mod two_borrows {
    struct T {
        name: Option<String>,
        path: String,
    }
    fn name_or_panic(t: &T) -> &str {
        t.name.as_deref().unwrap()
    }
    fn legacy(a: &str, n: &str) -> Option<String> {
        Some(format!("{a}{n}"))
    }
    fn target_path(
        t: &T,
        inferred: &[(String, String)],
        legacy: &mut dyn FnMut(&T) -> Option<String>,
    ) -> Result<String, String> {
        if inferred.is_empty() {
            legacy(t).ok_or(String::new())
        } else {
            Ok(t.path.clone())
        }
    }
    fn go(mut bins: Vec<T>, w: &mut Vec<String>) -> Result<Vec<T>, String> {
        let inferred = vec![];
        for bin in &mut bins {
            let path = target_path(bin, &inferred, &mut |_| {
                if let Some(l) = legacy("x", name_or_panic(bin)) {
                    w.push(format!("{l}"));
                    Some(l)
                } else {
                    None
                }
            });
            let path = match path {
                Ok(p) => p,
                Err(e) => return Err(e),
            };
            bin.path = path;
        }
        Ok(bins)
    }
    pub fn main() {
        let mut w = vec![];
        let b = go(
            vec![T {
                name: Some("n".into()),
                path: "p".into(),
            }],
            &mut w,
        )
        .unwrap();
        println!("{} {:?}", b[0].path, w);
    }
}
mod boxed_as_unknown {
    trait D {
        fn f(&self) -> u8;
    }
    struct A;
    struct B;
    impl D for A {
        fn f(&self) -> u8 {
            1
        }
    }
    impl D for B {
        fn f(&self) -> u8 {
            2
        }
    }
    fn take(d: Box<dyn D + '_>) -> u8 {
        d.f()
    }
    fn mk() -> Result<A, String> {
        Ok(A)
    }
    fn go(x: bool) -> Result<u8, String> {
        let ops = if x {
            Box::new(mk()?) as Box<_>
        } else {
            Box::new(B) as Box<_>
        };
        Ok(take(ops))
    }
    pub fn main() {
        println!("{:?} {:?}", go(true), go(false));
    }
}
mod components {
    use std::ffi::OsStr;
    use std::fmt::Display;
    use std::path::{Component, Path};
    fn c2(c: Component<'_>, p: impl Display) -> Result<&OsStr, String> {
        match c {
            Component::Normal(o) => Ok(o),
            _ => Err(format!("{p}")),
        }
    }
    fn b2<'a>(c: &'a [u8], p: &str) -> Result<&'a OsStr, String> {
        std::str::from_utf8(c)
            .map(OsStr::new)
            .map_err(|_| p.to_string())
    }
    trait T {
        fn cs(&self) -> impl Iterator<Item = Result<&OsStr, String>>;
    }
    impl T for &Path {
        fn cs(&self) -> impl Iterator<Item = Result<&OsStr, String>> {
            self.components().map(|c| c2(c, self.display()))
        }
    }
    impl T for &str {
        fn cs(&self) -> impl Iterator<Item = Result<&OsStr, String>> {
            self.split('/')
                .filter_map(|c| Some(b2(c.as_bytes(), (*self).into())))
        }
    }
    pub fn main() {
        println!(
            "{:?} {:?}",
            Path::new("/a/b").cs().collect::<Vec<_>>(),
            "a/b".cs().collect::<Vec<_>>()
        );
    }
}
mod reference_captured {
    struct Pkg {
        t: Vec<u8>,
    }
    struct P<'a> {
        pkg: &'a Pkg,
        t: &'a u8,
        f: bool,
    }
    struct G<'a> {
        ps: &'a [&'a Pkg],
    }
    impl<'a> G<'a> {
        fn go(&self, pred: impl Fn(&u8) -> bool, f: bool) -> Vec<P<'a>> {
            self.ps
                .iter()
                .flat_map(|pkg| pkg.t.iter().filter(|t| pred(t)).map(|t| P { pkg, t, f }))
                .collect()
        }
    }
    pub fn main() {
        let a = Pkg { t: vec![1, 2, 3] };
        let v = [&a, &a];
        let g = G { ps: &v };
        for p in g.go(|t| *t > 1, true) {
            print!("{} {} {};", p.pkg.t.len(), p.t, p.f);
        }
        println!();
    }
}
mod called_through_guard {
    use std::cell::RefCell;
    pub fn main() {
        let v = vec![1, 2, 3, 4];
        let mut n = 0;
        let m = RefCell::new(|a: usize, e: &i32| {
            n += 1;
            a > 0 && e % 2 == 0
        });
        let x: Vec<_> = v
            .iter()
            .enumerate()
            .filter(|(i, e)| m.borrow_mut()(*i, e))
            .collect();
        let y: Vec<_> = v
            .iter()
            .enumerate()
            .filter(|(i, e)| !m.borrow_mut()(*i, e))
            .collect();
        drop((x.len(), y.len()));
        println!("{x:?} {y:?}");
        drop(m);
        println!("{n}");
    }
}
mod indexed_by_wanted {
    #[derive(Clone, Debug, PartialEq)]
    struct Unit(u8);
    struct De<I: Iterator, F> {
        i: std::iter::Peekable<I>,
        f: F,
    }
    impl<I: Iterator, F: FnMut(&I::Item, &I::Item) -> bool> Iterator for De<I, F> {
        type Item = I::Item;
        fn next(&mut self) -> Option<I::Item> {
            let a = self.i.next()?;
            while let Some(b) = self.i.peek() {
                if !(self.f)(&a, b) {
                    break;
                }
                self.i.next();
            }
            Some(a)
        }
    }
    trait It: Iterator {
        fn dd<F: FnMut(&Self::Item, &Self::Item) -> bool>(self, f: F) -> De<Self, F>
        where
            Self: Sized,
        {
            De {
                i: self.peekable(),
                f,
            }
        }
    }
    impl<I: Iterator> It for I {}
    use std::collections::HashMap;
    struct Br {
        g: HashMap<Unit, Vec<u8>>,
    }
    pub fn main() {
        let r = vec![Unit(1), Unit(1), Unit(2)];
        let b = Br {
            g: [(Unit(1), vec![7, 8]), (Unit(2), vec![])]
                .into_iter()
                .collect(),
        };
        let us = &r
            .iter()
            .filter(|u| u.0 > 0)
            .dd(|a, b| a.0 == b.0)
            .collect::<Vec<_>>();
        for u in us {
            for d in &b.g[u] {
                print!("{d} ");
            }
            println!("{u:?}");
        }
    }
    impl Eq for Unit {}
    impl std::hash::Hash for Unit {
        fn hash<H: std::hash::Hasher>(&self, h: &mut H) {
            self.0.hash(h)
        }
    }
}
mod reborrowed_state {
    struct St<'a> {
        set: &'a [u8],
        n: u32,
    }
    fn res<'a>(s: &'a [u8], k: &u8) -> Vec<&'a u8> {
        s.iter().filter(|x| *x > k).collect()
    }
    fn nd(s: &mut St<'_>, t: &u8) -> Result<u32, String> {
        s.n += *t as u32;
        Ok(s.n)
    }
    fn go(s: &mut St<'_>, ts: &[u8], id: u8) -> Result<Vec<u32>, String> {
        ts.iter()
            .filter(|t| match Some(id) {
                Some(_) => {
                    let rf = res(s.set, &id);
                    rf.iter().all(|f| **f != **t)
                }
                None => false,
            })
            .map(|t| nd(s, t))
            .collect()
    }
    pub fn main() {
        let mut s = St {
            set: &[1, 2, 3],
            n: 0,
        };
        println!("{:?}", go(&mut s, &[1, 5, 3], 1));
    }
}
mod moved_action {
    struct Cx {
        url: Option<String>,
    }
    enum Ac {
        G(Cx),
        S(u8),
    }
    impl Ac {
        fn context(&self) -> Option<&Cx> {
            match self {
                Ac::G(c) => Some(c),
                _ => None,
            }
        }
    }
    fn wc<F: FnMut(Ac) -> Result<u8, String>>(f: F) -> F {
        f
    }
    pub fn main() {
        let ru = "x";
        let mut seen = vec![];
        let ufa: &mut dyn FnMut(&str) = &mut |s| seen.push(s.to_string());
        let mut auth = |a: Ac| -> Result<u8, u8> {
            match a {
                Ac::S(n) => Err(n),
                _ => Ok(1),
            }
        };
        let mut c = wc(move |action: Ac| {
            if let Some(url) = action
                .context()
                .and_then(|g| g.url.as_ref().filter(|u| *u != ru))
            {
                ufa(url.as_ref());
            }
            auth(action).map_err(|e| format!("{e}"))
        });
        println!(
            "{:?} {:?} {:?}",
            c(Ac::G(Cx {
                url: Some("y".into())
            })),
            c(Ac::G(Cx {
                url: Some("x".into())
            })),
            c(Ac::S(3))
        );
        drop(c);
        println!("{seen:?}");
    }
}
mod boxed_once {
    use std::sync::Arc;
    use std::sync::Mutex;
    struct Deps {
        v: u8,
    }
    struct Out(u8);
    struct Work(Box<dyn FnOnce(u8) -> Result<(), String> + Send>);
    impl Work {
        fn new<F>(f: F) -> Work
        where
            F: FnOnce(u8) -> Result<(), String> + Send + 'static,
        {
            Work(Box::new(f))
        }
    }
    fn lf() -> Result<
        (
            Box<dyn FnOnce(&Deps, Option<u8>) -> Result<Option<Vec<u8>>, String> + Send>,
            bool,
        ),
        String,
    > {
        Ok((
            Box::new(|d: &Deps, o| Ok(Some(vec![d.v, o.unwrap_or(1)]))),
            true,
        ))
    }
    fn go(o: Arc<Mutex<Out>>) -> Result<Work, String> {
        let l = Arc::new(Mutex::new(vec![]));
        let (gen_local, _x) = lf()?;
        Ok(Work::new(move |_| {
            let outs = o.lock().unwrap();
            let out = &outs.0;
            let deps = Deps { v: *out };
            if let Some(n) = (gen_local)(&deps, None)? {
                *l.lock().unwrap() = n;
                println!("{:?}", l.lock().unwrap());
            }
            Ok(())
        }))
    }
    pub fn main() {
        let w = go(Arc::new(Mutex::new(Out(7)))).unwrap();
        (w.0)(1).unwrap();
    }
}
fn main() {
    println!("error_source");
    error_source::main();
    println!("boxed_shorter");
    boxed_shorter::main();
    println!("grouped");
    grouped::main();
    println!("entries");
    entries::main();
    println!("two_borrows");
    two_borrows::main();
    println!("boxed_as_unknown");
    boxed_as_unknown::main();
    println!("components");
    components::main();
    println!("reference_captured");
    reference_captured::main();
    println!("called_through_guard");
    called_through_guard::main();
    println!("indexed_by_wanted");
    indexed_by_wanted::main();
    println!("reborrowed_state");
    reborrowed_state::main();
    println!("moved_action");
    moved_action::main();
    println!("boxed_once");
    boxed_once::main();
}
