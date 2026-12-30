/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// A parser's combinators over a stream's own slice.
#![allow(dead_code, unused)]
mod combinators {
    trait Parser<I, O, E> {
        fn pn(&mut self, i: &mut I) -> Result<O, E>;
        fn void(self) -> Vo<Self, I, O, E>
        where
            Self: Sized,
        {
            Vo(self, std::marker::PhantomData)
        }
        fn take(self) -> Tk<Self, I, O, E>
        where
            Self: Sized,
            I: St,
        {
            Tk(self, std::marker::PhantomData)
        }
    }
    struct Vo<P, I, O, E>(P, std::marker::PhantomData<(I, O, E)>);
    struct Tk<P, I, O, E>(P, std::marker::PhantomData<(I, O, E)>);
    trait St {
        type Token;
        type Slice;
        fn nx(&mut self) -> Option<Self::Token>;
        fn sl(&mut self) -> Self::Slice;
    }
    trait Cmp<T> {
        fn cmp(&mut self, t: T) -> bool;
    }
    #[derive(Clone, Copy)]
    struct Cl<T>(T);
    trait PE<I>: Sized {
        fn fi(i: &I) -> Self;
    }
    trait AsC {
        fn asc(self) -> char;
    }
    impl AsC for char {
        fn asc(self) -> char {
            self
        }
    }
    impl<I, O, E, P: Parser<I, O, E>> Parser<I, (), E> for Vo<P, I, O, E> {
        fn pn(&mut self, i: &mut I) -> Result<(), E> {
            self.0.pn(i).map(|_| ())
        }
    }
    impl<I: St, O, E: PE<I>, P: Parser<I, O, E>> Parser<I, I::Slice, E> for Tk<P, I, O, E> {
        fn pn(&mut self, i: &mut I) -> Result<I::Slice, E> {
            self.0.pn(i).map(|_| i.sl())
        }
    }
    impl<'a, I: St, O, E, F: FnMut(&mut I) -> Result<O, E> + 'a> Parser<I, O, E> for F {
        fn pn(&mut self, i: &mut I) -> Result<O, E> {
            self(i)
        }
    }
    impl<I: St + Cmp<char>, E: PE<I>> Parser<I, I::Token, E> for char {
        fn pn(&mut self, i: &mut I) -> Result<I::Token, E> {
            if i.cmp(*self) {
                Ok(i.nx().unwrap())
            } else {
                Err(E::fi(i))
            }
        }
    }
    impl<I: St + Cmp<Cl<&'static str>>, E: PE<I>> Parser<I, I::Slice, E> for Cl<&'static str> {
        fn pn(&mut self, i: &mut I) -> Result<I::Slice, E> {
            if i.cmp(*self) {
                Ok(i.sl())
            } else {
                Err(E::fi(i))
            }
        }
    }
    impl<I: St, O1, O2, E: PE<I>, A: Parser<I, O1, E>, B: Parser<I, O2, E>> Parser<I, (O1, O2), E>
        for (A, B)
    {
        fn pn(&mut self, i: &mut I) -> Result<(O1, O2), E> {
            let a = self.0.pn(i)?;
            Ok((a, self.1.pn(i)?))
        }
    }
    struct S(&'static str, usize);
    impl St for S {
        type Token = char;
        type Slice = &'static str;
        fn nx(&mut self) -> Option<char> {
            let c = self.0[self.1..].chars().next();
            self.1 += c.map_or(0, |c| c.len_utf8());
            c
        }
        fn sl(&mut self) -> &'static str {
            &self.0[..self.1]
        }
    }
    impl Cmp<char> for S {
        fn cmp(&mut self, c: char) -> bool {
            self.0[self.1..].starts_with(c)
        }
    }
    impl Cmp<Cl<&'static str>> for S {
        fn cmp(&mut self, c: Cl<&'static str>) -> bool {
            let r = self.0[self.1..].to_lowercase().starts_with(c.0);
            if r {
                self.1 += c.0.len()
            }
            r
        }
    }
    #[derive(Debug)]
    struct Er;
    impl PE<S> for Er {
        fn fi(_: &S) -> Er {
            Er
        }
    }
    fn dig<I: St, E: PE<I>>(i: &mut I) -> Result<I::Slice, E>
    where
        I::Token: AsC,
    {
        let _ = i.nx().map(AsC::asc);
        Ok(i.sl())
    }
    fn any<I: St, E: PE<I>>(i: &mut I) -> Result<I::Token, E> {
        i.nx().ok_or_else(|| E::fi(i))
    }
    fn pk<I: St, E: PE<I>>(i: &mut I) -> Result<Option<char>, E>
    where
        I::Token: AsC,
    {
        let _ = i;
        Ok(Some('n'))
    }
    fn tr<I, O, E>(p: impl Parser<I, O, E>) -> impl Parser<I, O, E> {
        p
    }
    macro_rules! d { ($s:expr; $($p:pat => $a:expr),+ $(,)?) => { tr(move |i: &mut _| { let n = $s.pn(i)?; match n { $($p => $a.pn(i),)* } }) } }
    fn go<I, E: PE<I>>(i: &mut I) -> Result<I::Slice, E>
    where
        I: St + Cmp<Cl<&'static str>> + Cmp<char>,
        I::Token: AsC,
    {
        d! { pk; Some('N') | Some('n') => Cl("nan").void(), Some('+') => (any, dig).void(), Some('.') => ('.', dig).void(), _ => (dig, dig).void(), }.take().pn(i)
    }
    pub fn main() {
        println!("{:?}", go::<_, Er>(&mut S("nanx", 0)));
    }
}
mod functions {
    trait P<I, O> {
        fn pn(&mut self, i: &mut I) -> O;
    }
    impl<I: Copy, O, F: FnMut(&mut I) -> O> P<I, O> for F {
        fn pn(&mut self, i: &mut I) -> O {
            self(i)
        }
    }
    fn pk<I: Copy>(i: &mut I) -> Option<char> {
        let _ = i;
        Some('n')
    }
    fn tr<I, O>(p: impl P<I, O>) -> impl P<I, O> {
        p
    }
    fn go<I: Copy>(i: &mut I) -> u8 {
        tr(move |i: &mut _| {
            let n = pk.pn(i);
            match n {
                Some('n') => 1,
                _ => 2,
            }
        })
        .pn(i)
    }
    pub fn main() {
        println!("{}", go(&mut 3));
    }
}
mod slices {
    use std::marker::PhantomData;
    trait St {
        type Slice;
        fn sl(&mut self) -> Self::Slice;
    }
    trait P<I, O> {
        fn pn(&mut self, i: &mut I) -> O;
        fn void(self) -> Vo<Self, I, O>
        where
            Self: Sized,
        {
            Vo(self, PhantomData)
        }
    }
    impl St for u8 {
        type Slice = u8;
        fn sl(&mut self) -> u8 {
            *self
        }
    }
    struct Vo<Q, I, O>(Q, PhantomData<(I, O)>);
    struct Cl(u8);
    impl<I: St> P<I, I::Slice> for Cl {
        fn pn(&mut self, i: &mut I) -> I::Slice {
            i.sl()
        }
    }
    impl<I, O, Q> Vo<Q, I, O> {
        fn q(&mut self, i: &mut I) {}
    }
    fn void2<S: P<I, O>, I, O>(s: S, i: I) -> Vo<S, I, O> {
        Vo(s, PhantomData)
    }
    fn go(i: &mut u8) {
        let v = void2(Cl(1), 3u8);
    }
    pub fn main() {}
}
mod slices_again {
    use std::marker::PhantomData;
    trait St {
        type Slice;
        fn sl(&mut self) -> Self::Slice;
    }
    trait P<I, O> {
        fn pn(&mut self, i: &mut I) -> O;
        fn void(self) -> Vo<Self, I, O>
        where
            Self: Sized,
        {
            Vo(self, PhantomData)
        }
    }
    impl St for u8 {
        type Slice = u8;
        fn sl(&mut self) -> u8 {
            *self
        }
    }
    struct Vo<Q, I, O>(Q, PhantomData<(I, O)>);
    struct Cl(u8);
    impl<I: St> P<I, I::Slice> for Cl {
        fn pn(&mut self, i: &mut I) -> I::Slice {
            i.sl()
        }
    }
    impl<I, O, Q> Vo<Q, I, O> {
        fn q(&mut self, i: &mut I) {}
    }
    fn void2<S: P<I, O>, I, O>(s: S, i: Option<I>) -> Vo<S, I, O> {
        Vo(s, PhantomData)
    }
    fn go(i: &mut u8) {
        let mut k = None;
        let v = void2(Cl(1), k);
        k = Some(1u8);
    }
    pub fn main() {}
}
mod free_function {
    use std::marker::PhantomData;
    trait St {
        type Slice;
        fn sl(&mut self) -> Self::Slice;
    }
    trait P<I, O> {
        fn pn(&mut self, i: &mut I) -> O;
    }
    fn void<S: P<I, O>, I, O>(s: S) -> Vo<S, I, O> {
        Vo(s, PhantomData)
    }
    struct Vo<Q, I, O>(Q, PhantomData<(I, O)>);
    struct Cl(u8);
    impl<I: St> P<I, I::Slice> for Cl {
        fn pn(&mut self, i: &mut I) -> I::Slice {
            i.sl()
        }
    }
    impl<I, O, Q> Vo<Q, I, O> {
        fn q(&mut self, i: &mut I) {}
    }
    fn go<I: St>(i: &mut I) {
        let mut v = void(Cl(1));
        v.q(i)
    }
    pub fn main() {}
}
fn main() {
    println!("combinators");
    combinators::main();
    println!("functions");
    functions::main();
    println!("slices");
    slices::main();
    println!("slices_again");
    slices_again::main();
    println!("free_function");
    free_function::main();
}
