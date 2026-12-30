/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// Constants of traits and const functions, by generic arguments.
#![allow(dead_code, unused)]
mod crc_table {
    const W: usize = 8;
    const P: usize = 0xedb88320;
    const fn m(m: u32, mut a: u32) -> u32 {
        let mut p = 0u32;
        let mut i = 0;
        while i < 32 {
            if m & (0x80000000 >> i) != 0 {
                p ^= a;
            }
            a = (a >> 1) ^ ((a & 1) * P as u32);
            i += 1;
        }
        p
    }
    const fn x8(n: u32) -> u32 {
        let mut p = 0x80000000u32;
        let mut i = 0;
        while i < n {
            p = m(p, 0x00800000);
            i += 1;
        }
        p
    }
    const fn t<const Z: usize, const Q: usize>() -> [[u32; Z]; Q] {
        let mut a = [[0; Z]; Q];
        let mut k = 0;
        while k < Q {
            let mut i = 0;
            while i < Z {
                a[k][i] = m(x8(k as u32 + 1), i as u32);
                i += 1;
            }
            k += 1;
        }
        a
    }
    static T: [[u32; 256]; W] = t::<256, W>();
    pub fn main() {
        println!("{} {}", T[0][1], T[7][255]);
    }
}
mod durations {
    #[derive(Clone, Copy)]
    struct D(i64);
    impl D {
        const MIN: D = D(-4);
        const fn t(self) -> i64 {
            self.0 * 2
        }
    }
    struct R<const A: i64, const B: i64>;
    impl<const A: i64, const B: i64> R<A, B> {
        fn s() -> i64 {
            B - A
        }
    }
    type S = R<{ D::MIN.t() }, { D(3).t() }>;
    struct Bl<const N: usize, T>([T; N]);
    impl<const N: usize, T: Copy> Bl<N, T> {
        const fn b(self) -> [T; N] {
            const P: &[u8; 3] = b"abc";
            let l: [u8; P.len() + h::MAX] = h::f(*P);
            let _ = l[0];
            self.0
        }
    }
    mod h {
        pub const MAX: usize = 4;
        pub const fn f(p: [u8; 3]) -> [u8; 7] {
            [p[0]; 7]
        }
    }
    const fn im(x: i32) -> i32 {
        1 << x
    }
    const A: i32 = 2;
    pub const Q: i32 = im(A);
    pub fn main() {
        println!("{} {} {:?}", S::s(), Q, Bl([1, 2]).b());
    }
}
mod messages {
    mod errs {
        use std::ops::Deref;
        pub fn f(x: &i32) -> i32 {
            *x.deref()
        }
    }
    #[derive(Clone, Copy, PartialEq, Debug)]
    enum N {
        A,
    }
    macro_rules! disp { ($s:expr; $($p:pat $(if $c:expr)? => $a:expr),+ $(,)?) => { tr("d", move |i: &mut _| { let n = $s.pn(i)?; match n { $($p $(if $c)? => $a.pn(i),)* } }) } }
    trait Pa<I, O, E> {
        fn pn(&mut self, i: &mut I) -> Result<O, E>;
        fn map<G, O2>(self, g: G) -> Mp<Self, G, O>
        where
            G: FnMut(O) -> O2,
            Self: Sized,
        {
            Mp(self, g, std::marker::PhantomData)
        }
        fn void(self) -> Vd<Self, O>
        where
            Self: Sized,
        {
            Vd(self, std::marker::PhantomData)
        }
    }
    struct Mp<P, G, O>(P, G, std::marker::PhantomData<O>);
    struct Vd<P, O>(P, std::marker::PhantomData<O>);
    impl<I, O, E, O2, P: Pa<I, O, E>, G: FnMut(O) -> O2> Pa<I, O2, E> for Mp<P, G, O> {
        fn pn(&mut self, i: &mut I) -> Result<O2, E> {
            self.0.pn(i).map(&mut self.1)
        }
    }
    impl<I, O, E, P: Pa<I, O, E>> Pa<I, (), E> for Vd<P, O> {
        fn pn(&mut self, i: &mut I) -> Result<(), E> {
            self.0.pn(i).map(|_| ())
        }
    }
    impl<I, O, E, F: FnMut(&mut I) -> Result<O, E>> Pa<I, O, E> for F {
        fn pn(&mut self, i: &mut I) -> Result<O, E> {
            self(i)
        }
    }
    fn tr<I, O, E>(_: &'static str, p: impl Pa<I, O, E>) -> impl Pa<I, O, E> {
        p
    }
    trait St {
        type T: Clone + Ch;
        fn nx(&mut self) -> Option<Self::T>;
    }
    trait Ch {
        fn ch(self) -> char;
    }
    impl Ch for char {
        fn ch(self) -> char {
            self
        }
    }
    struct Sx(&'static str);
    impl St for Sx {
        type T = char;
        fn nx(&mut self) -> Option<char> {
            let c = self.0.chars().next();
            if c.is_some() {
                self.0 = &self.0[1..];
            }
            c
        }
    }
    fn any<I: St, E>(i: &mut I) -> Result<<I as St>::T, E> {
        Ok(i.nx().unwrap())
    }
    fn opt<I, O, E, P: Pa<I, O, E>>(mut p: P) -> impl Pa<I, Option<O>, E> {
        move |i: &mut I| p.pn(i).map(Some)
    }
    fn num<I: St, E>(i: &mut I) -> Result<(), E>
    where
        <I as St>::T: Ch + Clone,
    {
        while let Some(_) = i.nx() {}
        Ok(())
    }
    fn take<I: St, E>(i: &mut I) -> Result<(), E>
    where
        <I as St>::T: Ch + Clone,
    {
        disp! { opt(any.map(Ch::ch)); Some('N') | Some('n') => any.void(), Some('+') => num.void(), _ => num, }.pn(i)
    }
    pub fn main() {
        let mut s = Sx("Nab");
        println!(
            "{:?} {} {} {:?}",
            take::<_, ()>(&mut s),
            s.0,
            errs::f(&3),
            N::A
        );
    }
}
mod longest_number {
    mod private {
        pub trait Sealed: Copy {
            type Buffer: 'static;
            fn n(self) -> usize;
        }
    }
    use self::private::Sealed;
    trait Unsigned {
        const LEN: usize;
    }
    impl Unsigned for u8 {
        const LEN: usize = 3;
    }
    impl Unsigned for u32 {
        const LEN: usize = 10;
    }
    impl Sealed for u8 {
        type Buffer = [u8; u8::LEN];
        fn n(self) -> usize {
            size_of::<Self::Buffer>()
        }
    }
    impl Sealed for i32 {
        type Buffer = [u8; 1 + <u32 as Unsigned>::LEN];
        fn n(self) -> usize {
            size_of::<Self::Buffer>()
        }
    }
    struct B<T: Sealed>(Option<T::Buffer>);
    pub fn main() {
        println!("{} {} {}", 1u8.n(), 2i32.n(), size_of::<B<i32>>());
    }
}
mod cast_argument {
    struct N<const O: u32>;
    impl<const O: u32> N<O> {
        fn new() -> u32 {
            O
        }
    }
    const T: i32 = 77;
    pub fn main() {
        N::<{ T as _ }>::new();
    }
}
mod flags {
    #[derive(Debug, Clone, Copy)]
    struct F(&'static str, bool);
    impl F {
        const fn new(s: &'static str) -> F {
            F(s, false)
        }
        const fn yes(mut self) -> F {
            self.1 = true;
            self
        }
        const fn s(&self) -> &'static str {
            self.0
        }
    }
    #[derive(Debug)]
    enum E<'a> {
        A(F),
        L(&'a [E<'a>]),
        S(&'a str),
    }
    #[derive(Debug)]
    struct W<'a>(E<'a>);
    impl<'a> E<'a> {
        const fn w(self) -> W<'a> {
            W(self)
        }
    }
    const fn g(a: &'static [&'static str]) -> usize {
        a.len()
    }
    static A: usize = g(&[{
        const N: F = F::new("q");
        N.s()
    }]);
    pub fn main() {
        println!("{:?}", A);
    }
}
mod matched {
    use std::num::NonZero;
    use std::ops::Add;
    struct A(i32);
    impl A {
        const M: A = A(match NonZero::new(3) {
            Some(n) => n.get(),
            None => 0,
        });
        const fn t(&self) -> i64 {
            self.0 as i64
        }
    }
    struct R<const N: i64>;
    struct W<T: ?Sized>(T);
    type S = R<{ A::M.t() }>;
    struct Z(S, u8);
    impl<T> Add<T> for W<Z> {
        type Output = u8;
        fn add(self, _: T) -> u8 {
            1
        }
    }
    impl<T> Add<T> for W<R<4>> {
        type Output = u8;
        fn add(self, _: T) -> u8 {
            2
        }
    }
    impl<T: Copy> Add<T> for W<W<T>> {
        type Output = u8;
        fn add(self, _: T) -> u8 {
            3
        }
    }
    trait Q {
        const X: u8;
    }
    impl<T> Q for W<T> {
        const X: u8 = 1;
    }
    impl Q for Z {
        const X: u8 = 2;
    }
    pub fn main() {
        println!("{} {}", W(Z(R, 1)) + 3, W(W(1)) + 3);
    }
}
mod nested {
    #[derive(Debug)]
    enum E {
        C,
        B(&'static [E]),
        O(Box<[E]>),
        N(u8),
    }
    impl E {
        const fn id(self) -> W {
            W { e: self }
        }
    }
    #[derive(Debug)]
    struct W {
        e: E,
    }
    const A: W = E::B(&[E::C, E::N(3), E::B(&[E::C])]).id();
    fn f() -> &'static [Option<Box<i32>>] {
        &[None, None]
    }
    pub fn main() {
        println!("{:?} {:?}", A, f());
        let x = &E::O(Box::new([E::C]));
        println!("{:?}", x);
    }
}
mod multiples {
    trait Mo<T, O> {
        const V: O;
    }
    #[derive(Clone, Copy)]
    struct Day;
    struct Hour;
    struct Minute;
    const fn mv<T, U, O>(_: T) -> O
    where
        T: Mo<U, O> + Copy,
    {
        T::V
    }
    impl Hour {
        pub const fn per_t<O>(larger: impl Mo<Self, O> + Copy) -> O {
            mv(larger)
        }
    }
    impl Mo<Hour, u8> for Day {
        const V: u8 = 24;
    }
    impl Mo<Hour, u32> for Day {
        const V: u32 = 24;
    }
    struct Ru<const A: u8, const B: u8>(u8);
    impl<const A: u8, const B: u8> Ru<A, B> {
        const M: u8 = B;
    }
    type Hours = Ru<0, { Hour::per_t::<u8>(Day) - 1 }>;
    struct T {
        h: Hours,
    }
    pub fn main() {
        let t = T { h: Ru(3) };
        println!("{} {}", Hours::M, t.h.0);
    }
}
mod per_unit {
    struct D;
    struct S;
    trait Per<T> {
        const V: T;
        type Out;
    }
    impl Per<i64> for (S, D) {
        const V: i64 = 5;
        type Out = i64;
    }
    trait M: Copy {}
    impl S {
        const fn per<T>(_: T) -> <T as X>::O
        where
            T: X + Copy,
        {
            T::R
        }
        const fn per_t<Out>(_u: D) -> Out
        where
            (S, D): Per<Out>,
            Out: Copy,
        {
            <(S, D) as Per<Out>>::V
        }
    }
    trait X {
        type O;
        const R: Self::O;
    }
    const fn f(a: i32) -> i64 {
        let d = (a as i64 - 4 as i64) * S::per_t::<i64>(D);
        let h = a as i64 * S::per_t::<i64>(D);
        d + h
    }
    pub fn main() {
        println!("{}", f(6));
    }
}
mod multiples_by_type {
    pub trait Mo<T, Output> {
        const VALUE: Output;
    }
    pub trait Df<T> {
        type Output;
    }
    const fn mv<T, U, O>(_: T) -> O
    where
        T: Mo<U, O> + Copy,
    {
        T::VALUE
    }
    macro_rules! st { ($(($t:ident, [$($i:ident $l:ident $v:expr),+], [$($f:ident $fl:ident $fv:expr),+]))+) => { $(#[derive(Clone, Copy)] pub struct $t; impl $t { pub const fn per_t<Output>(larger: impl Mo<Self, Output> + Copy) -> Output { mv(larger) } } $(impl Mo<$t, $i> for $l { const VALUE: $i = $v; })+ $(impl Mo<$t, $f> for $fl { const VALUE: $f = $fv; })+)+ } }
    st! { (Sec, [u32 Day 86400, i64 Day 86400, u32 Hour 3600, i64 Hour 3600, u8 Min 60, i64 Min 60], [f32 Day 86400., f64 Day 86400.]) (Day, [u8 Week 7, i64 Week 7], [f32 Week 7., f64 Week 7.]) (Hour, [u8 Day 24, i64 Day 24], [f32 Day 24., f64 Day 24.]) (Min, [u8 Hour 60], [f32 Hour 60.]) (Week, [u8 Week 1], [f32 Week 1.]) }
    #[derive(Clone, Copy)]
    struct U(i32);
    impl U {
        const MIN: U = U(-7);
        const MAX: U = U(9);
        const fn jd(self) -> i32 {
            self.0
        }
        const fn ts(self) -> i64 {
            let d = (self.jd() as i64 - 2 as i64) * Sec::per_t::<i64>(Day);
            let h = self.jd() as i64 * Sec::per_t::<i64>(Hour);
            d + h
        }
    }
    struct Ri<const A: i64, const B: i64>;
    impl<const A: i64, const B: i64> Ri<A, B> {
        const S: i64 = B - A;
    }
    type S = Ri<{ U::MIN.ts() }, { U::MAX.ts() }>;
    pub fn main() {
        println!("{}", S::S);
    }
}
mod written_by_macros {
    trait Free<T, const N: usize> {
        fn n(&self) -> usize {
            N
        }
    }
    impl<T> Free<T, 0> for () {}
    trait Bytes {}
    impl Bytes for u8 {}
    macro_rules! zero {
        ($t:ty) => {
            0
        };
        ($t:ty, $n:expr) => {
            $n
        };
    }
    macro_rules! twice {
        ($t:ty) => {
            zero!($t, zero!($t) + 1)
        };
    }
    unsafe trait B2 {}
    struct P<W>(W);
    unsafe impl<W> B2 for P<W>
    where
        W: Bytes,
        (): Free<Self, { zero!(W) }>,
    {
    }
    struct Q<const N: usize>;
    fn q<W>(_: W) -> Q<{ twice!(W) }> {
        Q::<{ zero!(W, 2) - 1 }>
    }
    fn l<W>(_: W) -> [u8; { zero!(W, 3) }] {
        [1; { zero!(W, [0u8; { zero!(W, 3) }].len()) }]
    }
    enum E {
        A = zero!(u8, 5),
    }
    fn is<T: B2>() {}
    pub fn main() {
        is::<P<u8>>();
        let _: Q<1> = q(3);
        println!("{:?} {}", l("a"), E::A as u8);
    }
}
fn main() {
    println!("crc_table");
    crc_table::main();
    println!("durations");
    durations::main();
    println!("messages");
    messages::main();
    println!("longest_number");
    longest_number::main();
    println!("cast_argument");
    cast_argument::main();
    println!("flags");
    flags::main();
    println!("matched");
    matched::main();
    println!("nested");
    nested::main();
    println!("multiples");
    multiples::main();
    println!("per_unit");
    per_unit::main();
    println!("multiples_by_type");
    multiples_by_type::main();
    println!("written_by_macros");
    written_by_macros::main();
}
