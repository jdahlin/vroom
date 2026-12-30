/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// Loans of conditions, arguments and callbacks.
#![allow(dead_code, unused)]
mod condition_ends {
    #[derive(Debug)]
    enum V {
        S(String),
        A(Arr),
    }
    impl V {
        fn s(&self) -> Option<&str> {
            if let V::S(s) = self {
                Some(s)
            } else {
                None
            }
        }
        fn a(&mut self) -> Option<&mut Arr> {
            if let V::A(a) = self {
                Some(a)
            } else {
                None
            }
        }
    }
    type It<'a> = Box<dyn Iterator<Item = &'a V> + 'a>;
    #[derive(Debug)]
    struct Arr(Vec<V>);
    impl Arr {
        fn iter(&self) -> It<'_> {
            Box::new(self.0.iter())
        }
        fn push<T: Into<V>>(&mut self, v: T) {
            self.0.push(v.into())
        }
    }
    impl From<&str> for V {
        fn from(s: &str) -> V {
            V::S(s.into())
        }
    }
    fn go(v: &mut V) {
        let feature = "u";
        if let Some(features) = v.a() {
            if !features
                .iter()
                .any(|f| f.s().map_or(false, |f| f == feature))
            {
                features.push(feature);
            }
        }
    }
    pub fn main() {
        let mut v = V::A(Arr(vec![]));
        go(&mut v);
        go(&mut v);
        println!("{v:?}");
    }
}
mod condition_not {
    type It<'a> = Box<dyn Iterator<Item = &'a String> + 'a>;
    fn it(a: &Vec<String>) -> It<'_> {
        Box::new(a.iter())
    }
    pub fn main() {
        let mut a = vec![String::new()];
        let f = &mut a;
        if !it(f).any(|f| f.len() == 3) {
            f.push(String::new());
        }
        println!("{}", a.len());
    }
}
mod condition_order {
    struct D(&'static str);
    impl Drop for D {
        fn drop(&mut self) {
            println!("drop {}", self.0)
        }
    }
    impl D {
        fn t(&self) -> bool {
            true
        }
        fn o(&self) -> Option<u8> {
            Some(1)
        }
    }
    fn d(s: &'static str) -> D {
        D(s)
    }
    pub fn main() {
        if d("a").t() {
            println!("in a")
        }
        if !d("b").t() {
        } else {
            println!("else b")
        }
        if d("c").t() && !d("d").t() {
        } else {
            println!("else cd")
        }
        if !(d("e").t() && d("f").t()) || d("g").t() {
            println!("in efg")
        }
        while !d("w").t() {}
        if !!d("h").o().is_some() {
            println!("in h")
        }
        let _x = if !d("i").t() {
            1
        } else {
            println!("else i");
            2
        };
    }
}
mod defaulted_alias {
    use std::io::{self, BufRead, Read};
    use std::ops::ControlFlow;
    type PA = ControlFlow<()>;
    #[derive(Clone, Copy)]
    enum Pl<'a> {
        Flush,
        D(&'a [u8]),
    }
    struct St<T> {
        r: T,
        d: &'static [Pl<'static>],
    }
    impl<T: Read> St<T> {
        fn reset(&mut self) {
            self.reset_with(&[])
        }
        fn reset_with(&mut self, d: &'static [Pl<'static>]) {
            self.d = d;
        }
    }
    pub struct Ws<'a, T, F>
    where
        T: Read,
    {
        p: &'a mut St<T>,
        h: Option<F>,
        pos: usize,
    }
    impl<T, F> Drop for Ws<'_, T, F>
    where
        T: Read,
    {
        fn drop(&mut self) {
            self.p.reset();
        }
    }
    impl<'a, T> Ws<'a, T, fn(bool, &[u8]) -> PA>
    where
        T: Read,
    {
        fn new(p: &'a mut St<T>) -> Self {
            Ws { p, h: None, pos: 0 }
        }
    }
    impl<'a, T, F> Ws<'a, T, F>
    where
        T: Read,
        F: FnMut(bool, &[u8]) -> PA,
    {
        fn reset_with(&mut self, d: &'static [Pl<'static>]) {
            self.p.reset_with(d);
        }
        fn line(&mut self, b: &mut String) -> io::Result<usize> {
            let mut x = [0u8; 2];
            let n = self.p.r.read(&mut x)?;
            b.push_str(std::str::from_utf8(&x[..n]).map_err(io::Error::other)?);
            if let Some(h) = self.h.as_mut() {
                let _ = h(false, &x);
            }
            Ok(n)
        }
    }
    impl<T, F> Read for Ws<'_, T, F>
    where
        T: Read,
        F: FnMut(bool, &[u8]) -> PA,
    {
        fn read(&mut self, b: &mut [u8]) -> io::Result<usize> {
            self.p.r.read(b)
        }
    }
    type PR<'a, T = &'static [u8]> = Ws<'a, T, fn(bool, &[u8]) -> PA>;
    fn status(r: &mut PR<'_>) -> io::Result<String> {
        let mut b = String::new();
        let n = r.line(&mut b)?;
        r.reset_with(&[Pl::Flush]);
        Ok(format!("{b}{n}"))
    }
    struct Ro<'a> {
        inner: PR<'a>,
    }
    impl io::Read for Ro<'_> {
        fn read(&mut self, b: &mut [u8]) -> io::Result<usize> {
            let n = self.inner.read(b)?;
            if n == 0 {
                self.inner.reset_with(&[Pl::Flush]);
                println!("{}", status(&mut self.inner)?);
            }
            Ok(n)
        }
    }
    pub fn main() {
        let mut s = St {
            r: &b"abcde"[..],
            d: &[],
        };
        let mut o = String::new();
        {
            let mut r = Ro {
                inner: Ws::new(&mut s),
            };
            r.read_to_string(&mut o).unwrap();
        }
        println!("{o} {}", s.d.len());
        println!(
            "{}",
            status(&mut Ws::new(&mut St {
                r: &b"xyz"[..],
                d: &[]
            }))
            .unwrap()
        );
    }
}
mod defaulted_alias_small {
    trait Rd {}
    impl Rd for u8 {}
    struct Ws<'a, T: Rd, F>(Option<F>, &'a mut T);
    impl<'a, T: Rd, F> Ws<'a, T, F>
    where
        F: FnMut(bool, &[u8]) -> u8,
    {
        fn a(&mut self) -> u8 {
            1
        }
    }
    type PR<'a, T = u8> = Ws<'a, T, fn(bool, &[u8]) -> u8>;
    fn s(r: &mut PR<'_>) -> u8 {
        r.a()
    }
    pub fn main() {
        println!("{}", s(&mut Ws(None, &mut 2)));
    }
}
mod callback_lends {
    struct Cx {
        url: Option<String>,
    }
    struct Ac(Cx);
    impl Ac {
        fn context(&self) -> Option<&Cx> {
            Some(&self.0)
        }
    }
    type Au<'a> = Box<dyn FnMut(Ac) -> Result<Option<u8>, String> + 'a>;
    struct Con<'b>(Option<Au<'b>>);
    impl<'a> Con<'a> {
        fn with<'b>(self, h: impl FnMut(Ac) -> Result<Option<u8>, String> + 'b) -> Con<'b> {
            Con(Some(Box::new(h)))
        }
    }
    fn conf() -> Result<Au<'static>, String> {
        Ok(Box::new(|_| Ok(None)) as Au<'_>)
    }
    fn retry(cb: &dyn Fn(&str, &mut dyn FnMut(&str)) -> Result<(), String>) {
        cb("p", &mut |s| println!("{s}")).unwrap()
    }
    pub fn main() {
        let ru = &String::from("x")[..];
        retry(&|_p, ufa: &mut dyn FnMut(&str)| {
            loop {
                let r = Ok::<u8, String>(1).and_then(|_| {
                    let ufa = &mut *ufa;
                    let mut auth = conf()?;
                    let c = Con(None).with(move |action: Ac| {
                        if let Some(url) = action
                            .context()
                            .and_then(|g| g.url.as_ref().filter(|u| *u != ru))
                        {
                            ufa(url.as_ref());
                        }
                        auth(action).map_err(|e| format!("{e}"))
                    });
                    c.0.unwrap()(Ac(Cx {
                        url: Some("y".into()),
                    }))?;
                    Ok(())
                });
                if r.is_ok() {
                    break;
                }
            }
            Ok(())
        });
    }
}
mod callback_unwritten {
    struct Ac(String);
    fn retry(cb: &dyn Fn(&str, &mut dyn FnMut(&str)) -> Result<(), String>) {
        cb("p", &mut |s| println!("{s}")).unwrap()
    }
    pub fn main() {
        retry(&|_p, ufa: &mut dyn FnMut(&str)| {
            let mut c = move |a: Ac| {
                ufa(&a.0);
                drop(a)
            };
            c(Ac(String::new()));
            Ok(())
        });
    }
}
mod argument_generic {
    #[derive(Debug, Clone)]
    struct L {
        m: String,
        f: bool,
    }
    pub fn main() {
        let mut l = L {
            m: "a".into(),
            f: true,
        };
        let log = &mut l;
        let old = std::mem::replace(
            log,
            L {
                m: log.m.clone() + "b",
                f: !log.f,
            },
        );
        println!("{old:?} {l:?}");
    }
}
mod argument_matched {
    #[derive(Debug, Clone)]
    struct L {
        m: String,
        f: bool,
    }
    enum C {
        D(u8),
        U { log: L },
    }
    pub fn main() {
        let mut c = C::U {
            log: L {
                m: "a".into(),
                f: true,
            },
        };
        match &mut c {
            C::D(_) => {}
            C::U { log } => {
                let old = std::mem::replace(
                    log,
                    L {
                        m: log.m.clone() + "b",
                        f: !log.f,
                    },
                );
                println!("{old:?} {log:?}");
            }
        }
    }
}
mod url_filter {
    #[derive(Debug, Clone, PartialEq)]
    struct Bs(Vec<u8>);
    #[repr(transparent)]
    #[derive(Debug, PartialEq)]
    struct B([u8]);
    impl B {
        fn n<T: ?Sized + AsRef<[u8]>>(t: &T) -> &B {
            unsafe { &*(t.as_ref() as *const [u8] as *const B) }
        }
    }
    impl std::ops::Deref for Bs {
        type Target = B;
        fn deref(&self) -> &B {
            B::n(&self.0)
        }
    }
    impl AsRef<B> for Bs {
        fn as_ref(&self) -> &B {
            self
        }
    }
    impl AsRef<[u8]> for Bs {
        fn as_ref(&self) -> &[u8] {
            &self.0
        }
    }
    impl PartialEq<str> for Bs {
        fn eq(&self, o: &str) -> bool {
            self.0 == o.as_bytes()
        }
    }
    impl<'a> PartialEq<&'a str> for Bs {
        fn eq(&self, o: &&'a str) -> bool {
            self.0 == o.as_bytes()
        }
    }
    struct Cx {
        url: Option<Bs>,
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
    struct Con<'b>(Option<Box<dyn FnMut(Ac) -> Result<Option<u8>, String> + 'b>>);
    impl<'a> Con<'a> {
        fn conf(&self) -> Result<impl FnMut(Ac) -> Result<Option<u8>, String> + use<>, String> {
            let z: Box<dyn FnMut(Ac) -> Result<Option<u8>, String>> = Box::new(|a| match a {
                Ac::S(n) => Err(format!("{n}")),
                _ => Ok(Some(1)),
            });
            Ok(z)
        }
        fn with<'b>(self, h: impl FnMut(Ac) -> Result<Option<u8>, String> + 'b) -> Con<'b> {
            Con(Some(Box::new(h)))
        }
    }
    fn go(ru: &str, ufa: &mut dyn FnMut(&B)) -> Result<(), String> {
        let ufa = &mut *ufa;
        let c = Con(None);
        let mut auth = c.conf()?;
        let c = c.with(move |action: Ac| {
            if let Some(url) = action
                .context()
                .and_then(|g| g.url.as_ref().filter(|u| *u != ru))
            {
                ufa(url.as_ref());
            }
            auth(action).map_err(|e| format!("{e}!"))
        });
        let mut f = c.0.unwrap();
        println!(
            "{:?} {:?} {:?}",
            f(Ac::G(Cx {
                url: Some(Bs(b"y".to_vec()))
            })),
            f(Ac::G(Cx {
                url: Some(Bs(b"x".to_vec()))
            })),
            f(Ac::S(3))
        );
        Ok(())
    }
    pub fn main() {
        let mut seen = vec![];
        go("x", &mut |s| seen.push(s.0.len())).unwrap();
        println!("{seen:?}");
    }
}
mod deps_lent {
    type R<T> = Result<T, String>;
    struct Deps {
        v: u8,
    }
    struct Out(u8);
    #[derive(Debug)]
    enum Lf {
        A(u8),
    }
    struct Work(Box<dyn FnOnce(&u8) -> R<()> + Send>);
    impl Work {
        fn new<F>(f: F) -> Work
        where
            F: FnOnce(&u8) -> R<()> + Send + 'static,
        {
            Work(Box::new(f))
        }
    }
    fn lf(
        x: bool,
    ) -> R<(
        Box<dyn FnOnce(&Deps, Option<&dyn Fn() -> R<String>>) -> R<Option<Vec<Lf>>> + Send>,
        bool,
    )> {
        if x {
            let k = 4;
            return Ok((
                Box::new(move |_: &Deps, _: Option<&dyn Fn() -> R<String>>| {
                    Ok(Some(vec![Lf::A(k)]))
                }),
                true,
            ));
        }
        Ok((
            Box::new(|d: &Deps, o: Option<&dyn Fn() -> R<String>>| {
                if let Some(o) = o {
                    println!("{}", o()?);
                }
                Ok(Some(vec![Lf::A(d.v)]))
            }),
            true,
        ))
    }
    fn go(o: std::sync::Arc<std::sync::Mutex<Out>>) -> R<Work> {
        let (gen_local, _x) = lf(false)?;
        Ok(Work::new(move |_| {
            let outs = o.lock().unwrap();
            let out = &outs.0;
            let deps = Deps { v: *out };
            if let Some(n) = (gen_local)(&deps, None)? {
                println!("{:?}", n);
            }
            Ok(())
        }))
    }
    pub fn main() {
        let w = go(std::sync::Arc::new(std::sync::Mutex::new(Out(7)))).unwrap();
        (w.0)(&1).unwrap();
    }
}
mod implied_by_fields {
    use std::fmt::Debug;
    #[derive(Debug)]
    struct Inner<'a, T, const N: usize> {
        parts: &'a mut [T; N],
        next: Option<Box<Outer<'a, T>>>,
    }
    #[derive(Debug)]
    struct Outer<'a, T> {
        inner: Inner<'a, T, 2>,
        count: u8,
    }
    #[derive(Debug)]
    struct Shell<'a, 'b, K, V> {
        held: (Outer<'a, (K, V)>, &'b u8),
    }
    trait Gives {
        type Item;
        fn give(self) -> Self::Item;
    }
    impl<'a, 'b, K: Debug, V: Debug> Gives for Shell<'a, 'b, K, V> {
        type Item = (&'a (K, V), &'b u8);
        fn give(self) -> Self::Item {
            let (outer, own) = self.held;
            (&outer.inner.parts[1], own)
        }
    }
    struct Deep<A, B>(std::marker::PhantomData<(A, B)>);
    struct Last<'a, T, L: Chain<T>> {
        now: &'a mut L::Next,
        of: std::marker::PhantomData<T>,
    }
    trait Chain<T> {
        type Next;
    }
    impl<T, A: Chain<T>, B> Chain<T> for Deep<A, B> {
        type Next = Deep<A::Next, B>;
    }
    impl<T> Chain<T> for u8 {
        type Next = T;
    }
    struct Many<'a, T: 'a> {
        of: Last<'a, T, Deep<Deep<u8, u8>, u8>>,
    }
    impl<'a, T> Many<'a, T> {
        fn lend(&mut self) -> &mut Deep<Deep<T, u8>, u8> {
            self.of.now
        }
    }
    pub fn main() {
        let mut a = [(1, 2u8), (3, 4)];
        let b = 9;
        println!(
            "{:?}",
            Shell {
                held: (
                    Outer {
                        inner: Inner {
                            parts: &mut a,
                            next: None
                        },
                        count: 1
                    },
                    &b
                )
            }
            .give()
        );
        let mut d = Deep(std::marker::PhantomData);
        let mut m = Many::<u16> {
            of: Last {
                now: &mut d,
                of: std::marker::PhantomData,
            },
        };
        let _ = m.lend();
    }
}
mod supertrait_callable {
    trait Sm {
        type Item;
    }
    trait St: Sm {
        fn done(&self) -> bool;
    }
    #[derive(Default)]
    pub struct Pn(u8);
    struct Sw<A, B, C, S> {
        a: A,
        b: B,
        c: C,
        s: S,
    }
    impl<A, B, C, S> Sm for Sw<A, B, C, S>
    where
        A: Sm,
        B: Sm<Item = A::Item>,
        C: FnMut(&mut S) -> Pn,
    {
        type Item = A::Item;
    }
    impl<A, B, C, S> St for Sw<A, B, C, S>
    where
        A: Sm,
        B: Sm<Item = A::Item>,
        C: FnMut(&mut S) -> Pn,
    {
        fn done(&self) -> bool {
            true
        }
    }
    struct Sel<A, B> {
        inner: Sw<A, B, fn(&mut Pn) -> Pn, Pn>,
    }
    impl<A: Sm, B: Sm<Item = A::Item>> Sm for Sel<A, B> {
        type Item = A::Item;
    }
    impl<A, B> St for Sel<A, B>
    where
        A: Sm,
        B: Sm<Item = A::Item>,
    {
        fn done(&self) -> bool {
            self.inner.done()
        }
    }
    impl Sm for u8 {
        type Item = u8;
    }
    fn nx(p: &mut Pn) -> Pn {
        Pn(p.0)
    }
    pub fn main() {
        println!(
            "{}",
            Sel {
                inner: Sw {
                    a: 0u8,
                    b: 1u8,
                    c: nx,
                    s: Pn(1)
                }
            }
            .done()
        );
    }
}
mod reference_written {
    fn a<K, V>(p: Option<&mut (K, V)>) -> Option<(&K, &mut V)> {
        p.map(|(ref k, ref mut v)| (k, v))
    }
    fn b<K, V>(p: Option<&mut (K, V)>) -> Option<(&K, &mut V)> {
        match p {
            Some((ref k, ref mut v)) => Some((k, v)),
            None => None,
        }
    }
    pub fn main() {
        let mut x = (1, 2);
        {
            let (k, v) = a(Some(&mut x)).unwrap();
            *v += *k;
        }
        let (k, v) = b(Some(&mut x)).unwrap();
        *v += *k;
        println!("{x:?}");
    }
}
fn main() {
    println!("condition_ends");
    condition_ends::main();
    println!("condition_not");
    condition_not::main();
    println!("condition_order");
    condition_order::main();
    println!("defaulted_alias");
    defaulted_alias::main();
    println!("defaulted_alias_small");
    defaulted_alias_small::main();
    println!("callback_lends");
    callback_lends::main();
    println!("callback_unwritten");
    callback_unwritten::main();
    println!("argument_generic");
    argument_generic::main();
    println!("argument_matched");
    argument_matched::main();
    println!("url_filter");
    url_filter::main();
    println!("deps_lent");
    deps_lent::main();
    println!("implied_by_fields");
    implied_by_fields::main();
    println!("supertrait_callable");
    supertrait_callable::main();
    println!("reference_written");
    reference_written::main();
}
