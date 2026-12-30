/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// Impls, projections and bounds as crates of crates.io have them.
#![allow(dead_code, unused)]
mod cow_deref {
    use std::{
        borrow::{Cow, ToOwned},
        ops::Deref,
        sync::Arc,
    };
    struct A<T: ?Sized>(Box<T>);
    struct Dy<T: ?Sized>(Box<dyn Deref<Target = T>>);
    impl<T: ?Sized> Deref for Dy<T> {
        type Target = T;
        fn deref(&self) -> &T {
            &self.0
        }
    }
    struct R<T: ?Sized>(Arc<T>);
    fn from<'a, B>(cow: Cow<'a, B>) -> Arc<B>
    where
        B: ToOwned + ?Sized,
        Arc<B>: From<&'a B> + From<B::Owned>,
    {
        match cow {
            Cow::Borrowed(s) => Arc::from(s),
            Cow::Owned(s) => Arc::from(s),
        }
    }
    pub fn main() {
        let _ = A(Box::new(1));
        let _ = R(Arc::new(1));
        println!("{}", *Dy(Box::new(Box::new(7))));
        println!(
            "{} {}",
            from(Cow::Borrowed("a")),
            from(Cow::<str>::Owned("b".into()))
        );
    }
}
mod guarded_map {
    use std::{cell::Ref, collections::HashMap, hash::Hash, marker::PhantomData, sync::Arc};
    trait Map<'a, K: 'a + Eq + Hash, V: 'a, S: 'a + Clone> {
        fn n(&'a self) -> &'a HashMap<K, V>;
        fn s(&self) -> Option<S> {
            None
        }
    }
    type Gu<'a, K, V> = (Arc<Ref<'a, HashMap<K, V>>>, std::slice::Iter<'a, (K, V)>);
    struct It<'a, K, V, S, M> {
        m: &'a M,
        c: Option<Gu<'a, K, V>>,
        p: PhantomData<S>,
    }
    struct Is<'a, K, S, M> {
        i: It<'a, K, (), S, M>,
    }
    struct Rm<'a, K>(&'a K);
    unsafe impl<'a, K, S, M> Sync for Is<'_, K, S, M>
    where
        K: 'a + Eq + Hash + Sync,
        S: 'a + Clone,
        M: Map<'a, K, (), S>,
    {
    }
    impl<'a, K: Eq + Hash, S: 'a + Clone, M: Map<'a, K, (), S>> Iterator for Is<'a, K, S, M> {
        type Item = Rm<'a, K>;
        fn next(&mut self) -> Option<Rm<'a, K>> {
            let _ = self.i.c.take();
            self.i.m.n().keys().next().map(Rm)
        }
    }
    impl<'a> Map<'a, i32, (), u8> for HashMap<i32, ()> {
        fn n(&'a self) -> &'a HashMap<i32, ()> {
            self
        }
    }
    pub fn main() {
        let mut h = HashMap::new();
        h.insert(4, ());
        println!(
            "{}",
            Is {
                i: It {
                    m: &h,
                    c: None,
                    p: PhantomData
                }
            }
            .next()
            .unwrap()
            .0
        );
    }
}
mod two_loads {
    use std::ops::Deref;
    use std::sync::Arc;
    trait Dy<T> {
        fn load(&self) -> i32;
    }
    trait Ac<T> {
        type G;
        fn load(&self) -> Self::G;
    }
    impl Dy<u8> for i32 {
        fn load(&self) -> i32 {
            *self
        }
    }
    struct Cv<D>(D);
    impl<T, D> Ac<T> for Cv<D>
    where
        D: Deref,
        D::Target: Dy<T>,
    {
        type G = i32;
        fn load(&self) -> i32 {
            self.0.load()
        }
    }
    pub fn main() {
        println!("{}", Ac::<u8>::load(&Cv(Arc::new(5))));
    }
}
mod typenum_add {
    use std::ops::Add;
    struct B1;
    struct UT;
    struct U<A, B>(A, B);
    type Add1<A> = <A as Add<self::B1>>::Output;
    impl Add<B1> for UT {
        type Output = U<UT, B1>;
        fn add(self, _: B1) -> Self::Output {
            U(UT, B1)
        }
    }
    impl<A: Add<B1>> Add<B1> for U<A, B1>
    where
        Add1<A>: Sized,
    {
        type Output = U<Add1<A>, UT>;
        fn add(self, b: B1) -> Self::Output {
            U(self.0 + b, UT)
        }
    }
    trait Per<T> {
        const V: T;
    }
    struct D;
    struct Sec;
    impl Per<i64> for D {
        const V: i64 = 86400;
    }
    impl Per<u32> for D {
        const V: u32 = 86400;
    }
    impl Sec {
        const fn per_t<T>(d: impl M<T>) -> T {
            let _ = &d;
            std::mem::forget(d);
            loop {}
        }
    }
    trait M<T> {}
    impl M<i64> for D {}
    impl M<u32> for D {}
    pub fn main() {
        let x: Add1<U<UT, B1>> = U(UT, B1) + B1;
        let _ = x;
        println!("{}", <D as Per<i64>>::V);
        if false {
            let _ = 3i64 * Sec::per_t::<i64>(D);
        }
    }
}
mod bytes_of_parts {
    unsafe trait Ul
    where
        Self: Sized,
        Self: Copy + 'static,
    {
        const N: usize;
        fn b(s: &[Self]) -> usize {
            s.len() * Self::N
        }
    }
    unsafe impl Ul for u8 {
        const N: usize = 1;
    }
    unsafe impl Ul for [u8; 4] {
        const N: usize = 4;
    }
    trait As: Copy {
        type U: Ul;
        fn t(self) -> Self::U;
    }
    impl As for u8 {
        type U = u8;
        fn t(self) -> u8 {
            self
        }
    }
    impl As for u32 {
        type U = [u8; 4];
        fn t(self) -> [u8; 4] {
            self.to_ne_bytes()
        }
    }
    #[derive(Clone, Copy)]
    struct Ni<U, const N: usize>(Option<U>);
    #[derive(Clone, Copy)]
    struct NU<U: Ul, const N: usize>(U);
    unsafe impl<U: Ul, const N: usize> Ul for NU<U, N> {
        const N: usize = U::N;
    }
    trait Nb<const N: usize> {
        const X: [u8; N];
    }
    impl Nb<1> for u8 {
        const X: [u8; 1] = [7];
    }
    impl<U: As, const N: usize> As for Ni<U, N>
    where
        U::U: Nb<N>,
    {
        type U = NU<U::U, N>;
        fn t(self) -> Self::U {
            NU(self.0.map(U::t).unwrap())
        }
    }
    struct Sl<T: As>([T::U]);
    impl<T: As> Sl<T> {
        fn n(&self) -> usize {
            T::U::b(&self.0)
        }
        fn s(&self) -> &[T::U] {
            &self.0
        }
    }
    trait OS {
        type S: Ar;
    }
    trait Ar: 'static {
        type T: Default + Copy;
    }
    struct S3;
    impl Ar for S3 {
        type T = u8;
    }
    #[derive(Clone)]
    struct H;
    impl OS for H {
        type S = S3;
    }
    struct Arr<U: Ar>(U::T);
    impl<U: Ar> Clone for Arr<U> {
        fn clone(&self) -> Self {
            Arr(self.0)
        }
    }
    type Out<T> = Arr<<T as OS>::S>;
    #[derive(Clone)]
    struct Ct<T: OS> {
        bytes: Out<T>,
    }
    pub fn main() {
        let _ = Sl::<u8>::n as fn(&Sl<u8>) -> usize;
        let _ = Sl::<u8>::s as for<'a> fn(&'a Sl<u8>) -> &'a [u8];
        println!(
            "{} {}",
            Ni::<u8, 1>(Some(3)).t().0,
            <NU<[u8; 4], 1> as Ul>::N
        );
        let c = Ct::<H> { bytes: Arr(4) };
        println!("{}", c.clone().bytes.0);
        let n = {
            let t = 5u16;
            let m = t as _;
            if m < 7usize {
                m
            } else {
                0
            }
        };
        println!("{n}");
    }
}
mod typenum_tuple {
    use std::ops::Add;
    pub struct B1;
    #[derive(Default)]
    pub struct UT;
    #[derive(Default)]
    pub struct UI<U, B>(U, B);
    pub trait Un {}
    impl Un for UT {}
    impl<U: Un, B> Un for UI<U, B> {}
    #[derive(Default)]
    pub struct Z;
    #[derive(Default)]
    pub struct O;
    type Add1<A> = <A as Add<crate::typenum_tuple::B1>>::Output;
    type Sum<A, B> = <A as Add<B>>::Output;
    impl UT {
        fn new() -> UT {
            UT
        }
    }
    impl<U: Default, B: Default> UI<U, B> {
        fn new() -> Self {
            Default::default()
        }
    }
    impl Add<B1> for UT {
        type Output = UI<UT, O>;
        fn add(self, _: B1) -> Self::Output {
            UI::new()
        }
    }
    impl<U: Un> Add<B1> for UI<U, Z> {
        type Output = UI<U, O>;
        fn add(self, _: B1) -> Self::Output {
            UI(self.0, O)
        }
    }
    impl<U: Un + Add<B1>> Add<B1> for UI<U, O>
    where
        Add1<U>: Un,
    {
        type Output = UI<Add1<U>, Z>;
        fn add(self, b: B1) -> Self::Output {
            UI(self.0 + b, Z)
        }
    }
    impl<U: Un> Add<UI<U, O>> for UT {
        type Output = UI<U, O>;
        fn add(self, r: UI<U, O>) -> Self::Output {
            r
        }
    }
    type U0 = UT;
    type U1 = UI<UT, O>;
    type U2 = UI<UI<UT, O>, Z>;
    trait Len {
        type Output;
        fn len(&self) -> Self::Output;
    }
    macro_rules! g { ($($t:ident)*, $u:ident) => { impl<$($t),*> Len for ($($t,)*) { type Output = <$crate::typenum_tuple::$u as core::ops::Add<$crate::typenum_tuple::B1>>::Output; fn len(&self) -> Self::Output { Self::Output::new() } } } }
    g!(A, U0);
    g!(A B, U1);
    g!(A B C, U2);
    trait V {
        const V: u32;
    }
    impl V for UT {
        const V: u32 = 0;
    }
    impl V for O {
        const V: u32 = 1;
    }
    impl V for Z {
        const V: u32 = 0;
    }
    impl<U: V, B: V> V for UI<U, B> {
        const V: u32 = U::V * 2 + B::V;
    }
    fn v<T: V>(_: T) -> u32 {
        T::V
    }
    pub fn main() {
        println!(
            "{} {} {} {}",
            v((1,).len()),
            v((1, 2).len()),
            v((1, 2, 3).len()),
            v(UT + U1::new())
        );
        let _: Option<Sum<UT, U1>> = None;
    }
}
mod caseless {
    struct U<S>(S);
    impl<S1: AsRef<str>, S2: AsRef<str>> PartialEq<U<S2>> for U<S1> {
        fn eq(&self, o: &U<S2>) -> bool {
            self.0.as_ref().len() == o.0.as_ref().len()
        }
    }
    fn e<A: AsRef<str>, B: AsRef<str>>(x: &U<A>, y: &U<B>) -> bool {
        &U(x.0.as_ref()) == y && x == &U(y.0.as_ref())
    }
    pub fn main() {
        println!("{}", e(&U("a"), &U(String::from("b"))));
    }
}
mod unsized_parameter {
    // impls of a type parameter that may be ?Sized: Sized is needed only at the methods
    pub struct M<R, T: ?Sized> {
        r: R,
        t: T,
    }
    impl<R: Default, T> M<R, T> {
        fn new(t: T) -> M<R, T> {
            M { r: R::default(), t }
        }
    }
    impl<R: Default, T: ?Sized + Default> Default for M<R, T> {
        fn default() -> M<R, T> {
            M::new(Default::default())
        }
    }
    #[derive(Debug, Default, Clone, Copy, PartialEq, Eq)]
    pub struct Z<S: ?Sized> {
        pub store: S,
    }
    #[repr(transparent)]
    #[derive(Debug, Default, Clone, Copy, PartialEq, Eq)]
    pub struct Z2<S: ?Sized> {
        pub store: S,
    }
    pub fn main() {
        let m: M<i32, u8> = Default::default();
        println!(
            "{} {} {:?} {:?}",
            m.r,
            m.t,
            Z::<u8>::default(),
            Z2 { store: 4 }.clone()
        );
    }
}
mod static_self {
    // a 'static bound of a trait's Self
    unsafe trait V: 'static {
        fn n(&self) -> usize;
    }
    unsafe trait U: Copy + 'static {}
    unsafe impl U for u8 {}
    unsafe impl<T> V for [T]
    where
        T: U,
    {
        fn n(&self) -> usize {
            self.len()
        }
    }
    #[derive(Clone, Copy)]
    struct O<A, B>(A, B);
    unsafe impl<A: U, B: U> U for O<A, B> {}
    trait Sz: 'static {
        type Out: Arr;
    }
    trait Arr: 'static {}
    struct X;
    impl Sz for X {
        type Out = [u8; 3];
    }
    impl Arr for [u8; 3] {}
    #[derive(Clone)]
    struct C<T: Sz> {
        a: Option<Box<T::Out>>,
    }
    pub fn main() {
        println!("{}", [O(1u8, 2u8)][..].n());
        let c = C::<X> { a: None };
        println!("{}", c.a.is_none());
    }
}
mod arc_from {
    use std::sync::Arc;
    fn f<B: ?Sized>(s: &B) -> Arc<B>
    where
        Arc<B>: for<'x> From<&'x B>,
    {
        Arc::from(s)
    }
    fn g<B: ?Sized>(s: &B) -> Arc<B>
    where
        Arc<B>: for<'x> From<&'x B>,
    {
        <Arc<B>>::from(s)
    }
    pub fn main() {}
}
mod either_text {
    struct U<S>(S);
    impl<S1: AsRef<str>, S2: AsRef<str>> PartialEq<U<S2>> for U<S1> {
        fn eq(&self, _: &U<S2>) -> bool {
            true
        }
    }
    fn e<A: AsRef<str>, B: AsRef<str>>(x: &U<A>, y: &U<B>) -> bool {
        *x == U(y.0.as_ref())
    }
    fn f<A: AsRef<str>>(x: &U<A>) -> bool {
        x == &U("a")
    }
    pub fn main() {}
}
mod arc_later {
    use std::sync::Arc;
    fn f<B: ?Sized>(s: &B) -> Arc<B>
    where
        Arc<B>: for<'x> From<&'x B>,
    {
        let a = Arc::from(s);
        a
    }
    trait Fr<T> {
        fn fr(t: T) -> Self;
    }
    struct A<T: ?Sized>(Box<T>);
    impl<T> Fr<T> for A<T> {
        fn fr(t: T) -> Self {
            A(Box::new(t))
        }
    }
    fn g<'a, B: ?Sized>(s: &'a B) -> A<B>
    where
        A<B>: Fr<&'a B>,
    {
        A::fr(s)
    }
    pub fn main() {}
}
mod text_of_text {
    use std::borrow::Borrow;
    pub fn main() {
        let v = vec![String::from("a")];
        let n = v
            .iter()
            .filter(|x| x.len() == 1)
            .map(|x| x.as_str())
            .collect::<Vec<_>>();
        assert_ne!(n, Vec::<&str>::new(), "x {}", 1);
    }
}
mod text_compared {
    struct Id(String);
    impl PartialEq<str> for Id {
        fn eq(&self, o: &str) -> bool {
            self.0 == *o
        }
    }
    impl PartialEq<&'_ str> for Id {
        fn eq(&self, o: &&str) -> bool {
            self.0 == **o
        }
    }
    impl PartialEq<String> for Id {
        fn eq(&self, o: &String) -> bool {
            self.0 == *o
        }
    }
    impl PartialEq for Id {
        fn eq(&self, o: &Id) -> bool {
            self.0 == o.0
        }
    }
    impl std::fmt::Debug for Id {
        fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
            f.write_str(&self.0)
        }
    }
    pub fn main() {
        let v = vec![Id("a".into())];
        let n = v
            .iter()
            .filter(|x| x.0.len() == 2)
            .map(|x| x)
            .collect::<Vec<_>>();
        assert_eq!(n, Vec::<&str>::new(), "x {}", 1);
        println!("k");
    }
}
mod caseless_enum {
    struct Un<S>(S);
    enum En<S> {
        A(Asc<S>),
        U(Un<S>),
    }
    struct Asc<S>(S);
    struct Uc<S>(En<S>);
    impl<S1: AsRef<str>, S2: AsRef<str>> PartialEq<Un<S2>> for Un<S1> {
        fn eq(&self, o: &Un<S2>) -> bool {
            self.0.as_ref() == o.0.as_ref()
        }
    }
    impl<S1: AsRef<str>, S2: AsRef<str>> PartialEq<Asc<S2>> for Asc<S1> {
        fn eq(&self, o: &Asc<S2>) -> bool {
            self.0.as_ref() == o.0.as_ref()
        }
    }
    impl<S1: AsRef<str>> PartialEq<str> for Asc<S1> {
        fn eq(&self, o: &str) -> bool {
            self.0.as_ref() == o
        }
    }
    impl<S: AsRef<str>> AsRef<str> for Asc<S> {
        fn as_ref(&self) -> &str {
            self.0.as_ref()
        }
    }
    impl<S1: AsRef<str>, S2: AsRef<str>> PartialEq<Uc<S2>> for Uc<S1> {
        fn eq(&self, o: &Uc<S2>) -> bool {
            match (&self.0, &o.0) {
                (&En::A(ref x), &En::A(ref y)) => x == y,
                (&En::U(ref x), &En::U(ref y)) => x == y,
                (&En::A(ref x), &En::U(ref y)) => &Un(x.as_ref()) == y,
                (&En::U(ref x), &En::A(ref y)) => x == &Un(y.as_ref()),
            }
        }
    }
    pub fn main() {
        println!(
            "{}",
            Uc(En::U(Un("a"))) == Uc(En::A(Asc(String::from("a"))))
        );
    }
}
mod squares {
    use std::ops::{Add, Mul, Shl};
    struct B1;
    struct UT;
    struct UI<U, B>(U, B);
    trait Un {}
    trait Bit {}
    trait Sr {
        type Output;
    }
    trait Ps {
        type Output;
    }
    trait Ge<R = Self> {
        type Output: Bit;
    }
    type Sq<A> = <A as Mul>::Output;
    type Add1<A> = <A as Add<B1>>::Output;
    type Sum<A, B> = <A as Add<B>>::Output;
    type Dbl<A> = <A as Shl<B1>>::Output;
    type GrEq<A, B> = <A as Ge<B>>::Output;
    type Sqrt<A> = <A as Sr>::Output;
    impl<U, Ba, Bb> Ps for UI<UI<U, Ba>, Bb>
    where
        U: Un,
        Ba: Bit,
        Bb: Bit,
        U: Sr,
        Sqrt<U>: Shl<B1>,
        Dbl<Sqrt<U>>: Add<B1>,
        Add1<Dbl<Sqrt<U>>>: Mul,
        Self: Ge<Sq<Add1<Dbl<Sqrt<U>>>>>,
        Dbl<Sqrt<U>>: Add<GrEq<Self, Sq<Add1<Dbl<Sqrt<U>>>>>>,
    {
        type Output = Sum<Dbl<Sqrt<U>>, GrEq<Self, Sq<Add1<Dbl<Sqrt<U>>>>>>;
    }
    pub fn main() {}
}
mod squares_shifted {
    use std::ops::{Add, Mul, Shl};
    struct B1;
    struct UI<U, B>(U, B);
    trait Ge<R = Self> {
        type Output;
    }
    type GrEq<A, B> = <A as Ge<B>>::Output;
    type Sq<A> = <A as Mul>::Output;
    trait X {
        type O;
    }
    impl<U, V> X for UI<U, V>
    where
        U: Mul,
        Self: Ge<Sq<U>>,
        V: Add<GrEq<Self, Sq<U>>>,
    {
        type O = GrEq<Self, Sq<U>>;
    }
    pub fn main() {}
}
mod squares_compared {
    use std::ops::{Add, Mul};
    struct B1;
    struct UI<U, B>(U, B);
    trait Ge<R = Self> {
        type Output;
    }
    type GrEq<A, B> = <A as Ge<B>>::Output;
    type Sq<A> = <A as Mul>::Output;
    type Add1<A> = <A as Add<B1>>::Output;
    type Sum<A, B> = <A as Add<B>>::Output;
    trait X {
        type O;
    }
    impl<U, V> X for UI<U, V>
    where
        U: Add<B1>,
        Add1<U>: Mul,
        Self: Ge<Sq<Add1<U>>>,
        U: Add<GrEq<Self, Sq<Add1<U>>>>,
    {
        type O = Sum<U, GrEq<Self, Sq<Add1<U>>>>;
    }
    pub fn main() {}
}
mod tuples_of_what_has_it {
    trait D<T> {
        fn s(&self, r: u8) -> T;
    }
    struct St;
    impl D<u8> for St {
        fn s(&self, r: u8) -> u8 {
            r
        }
    }
    impl D<char> for St {
        fn s(&self, r: u8) -> char {
            r as char
        }
    }
    macro_rules! tup { ($($t:ident)*) => { impl<$($t),*> D<($($t,)*)> for St where $(St: D<$t>),* { fn s(&self, r: u8) -> ($($t,)*) { ($(<St as D<$t>>::s(self, r),)*) } } } }
    tup!(A);
    tup!(A B);
    tup!(A B C);
    tup!(A B C E);
    tup!(A B C E F);
    tup!(A B C E F G);
    impl<T, const N: usize> D<[T; N]> for St
    where
        St: D<T>,
    {
        fn s(&self, r: u8) -> [T; N] {
            std::array::from_fn(|_| self.s(r))
        }
    }
    fn random<T>() -> T
    where
        St: D<T>,
    {
        St.s(65)
    }
    pub fn main() {
        let x: (u8, char, (u8, u8)) = random();
        println!("{x:?}");
        let y: [(u8, char); 2] = random();
        println!("{y:?}");
        let z = random::<u8>() + random::<u8>();
        println!("{z}");
        let (a, b): (u8, _) = random();
        let c: char = b;
        println!("{a}{c}");
    }
}
mod flat_map_of_a_function {
    pub trait TL {
        fn iter(&self) -> Box<dyn Iterator<Item = (&str, &Item)> + '_>;
        fn get<'s>(&'s self, k: &str) -> Option<&'s Item>;
    }
    pub struct Item(u8, Option<Box<Item>>);
    impl TL for Item {
        fn iter(&self) -> Box<dyn Iterator<Item = (&str, &Item)> + '_> {
            Box::new(self.1.iter().map(|x| ("a", &**x)))
        }
        fn get<'s>(&'s self, _: &str) -> Option<&'s Item> {
            self.1.as_deref()
        }
    }
    impl Item {
        fn tl(&self) -> Option<&dyn TL> {
            Some(self)
        }
    }
    struct Doc(Item);
    impl std::ops::Deref for Doc {
        type Target = Item;
        fn deref(&self) -> &Item {
            &self.0
        }
    }
    fn all(d: &Doc) -> usize {
        let q = dep(&d.0 as &dyn TL).chain(tgt(d));
        let w = q
            .map(|t| t.iter())
            .flatten()
            .filter_map(move |(n, v)| Some((n.to_owned(), v.0)));
        Some(("z".to_string(), 1u8)).into_iter().chain(w).count()
    }
    fn tgt(d: &Doc) -> impl Iterator<Item = &dyn TL> {
        d.get("t")
            .into_iter()
            .filter_map(Item::tl)
            .flat_map(|t| t.iter().map(|(_, v)| v).filter_map(Item::tl).flat_map(dep))
    }
    fn dep(d: &dyn TL) -> impl Iterator<Item = &dyn TL> {
        d.get("a")
            .into_iter()
            .chain(d.get("b"))
            .filter_map(Item::tl)
    }
    pub fn main() {
        let d = Doc(Item(
            4,
            Some(Box::new(Item(5, Some(Box::new(Item(6, None)))))),
        ));
        println!("{}", all(&d));
    }
}
fn main() {
    println!("cow_deref");
    cow_deref::main();
    println!("guarded_map");
    guarded_map::main();
    println!("two_loads");
    two_loads::main();
    println!("typenum_add");
    typenum_add::main();
    println!("bytes_of_parts");
    bytes_of_parts::main();
    println!("typenum_tuple");
    typenum_tuple::main();
    println!("caseless");
    caseless::main();
    println!("unsized_parameter");
    unsized_parameter::main();
    println!("static_self");
    static_self::main();
    println!("arc_from");
    arc_from::main();
    println!("either_text");
    either_text::main();
    println!("arc_later");
    arc_later::main();
    println!("text_of_text");
    text_of_text::main();
    println!("text_compared");
    text_compared::main();
    println!("caseless_enum");
    caseless_enum::main();
    println!("squares");
    squares::main();
    println!("squares_shifted");
    squares_shifted::main();
    println!("squares_compared");
    squares_compared::main();
    println!("tuples_of_what_has_it");
    tuples_of_what_has_it::main();
    println!("flat_map_of_a_function");
    flat_map_of_a_function::main();
}
