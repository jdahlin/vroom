/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// Which method is meant, and what a later use says of a type.
#![allow(dead_code, unused)]
#![allow(long_running_const_eval)]
mod named_before_bound {
    trait Ext {
        fn as_b(&self) -> u8;
    }
    impl Ext for [u8] {
        fn as_b(&self) -> u8 {
            1
        }
    }
    mod o {
        pub trait As {
            fn as_b(&self) -> u8;
        }
        impl As for &[u8] {
            fn as_b(&self) -> u8 {
                2
            }
        }
        impl As for str {
            fn as_b(&self) -> u8 {
                3
            }
        }
        impl As for [u8] {
            fn as_b(&self) -> u8 {
                4
            }
        }
    }
    fn f(x: impl o::As, y: &[u8]) -> (u8, u8) {
        (x.as_b(), y.as_b())
    }
    fn g<T>(x: T, y: &[u8]) -> (u8, u8)
    where
        T: o::As,
    {
        (x.as_b(), y.as_b())
    }
    pub fn main() {
        println!("{:?} {:?}", f(&b"ab"[..], b"c"), g(&b"q"[..], b"c"));
    }
}
mod bound_before_own {
    struct A;
    impl A {
        fn n(&self) -> u8 {
            1
        }
    }
    trait T {
        fn n(&self) -> u8;
    }
    impl T for A {
        fn n(&self) -> u8 {
            2
        }
    }
    fn f<X: T>(x: X) -> u8 {
        x.n()
    }
    fn g(x: impl T) -> u8 {
        x.n()
    }
    pub fn main() {
        println!("{} {} {}", A.n(), f(A), g(A));
    }
}
mod compared_before_known {
    struct It(Vec<&'static str>);
    trait Get {
        fn get(s: &str) -> Self;
    }
    impl Get for String {
        fn get(s: &str) -> String {
            s.to_string()
        }
    }
    impl Get for u8 {
        fn get(s: &str) -> u8 {
            s.len() as u8
        }
    }
    struct W;
    impl Get for W {
        fn get(_: &str) -> W {
            W
        }
    }
    impl It {
        fn key<K: Get>(&mut self) -> Result<Option<K>, String> {
            Ok(self.0.pop().map(|s| K::get(s)))
        }
        fn val<K: Get>(&mut self) -> Result<Option<K>, String> {
            Ok(self.0.pop().map(|s| K::get(s)))
        }
    }
    fn go(mut a: It) -> Result<(bool, Vec<(String, u8)>), String> {
        let mut w = false;
        let mut v = Vec::new();
        let r: &mut Vec<(String, u8)> = &mut v;
        while let Some(key) = a.key()? {
            if key == "workspace" {
                w = match a.val()? {
                    Some(W) => true,
                    None => false,
                };
            } else {
                let x = a.val()?;
                r.push((key, x.unwrap_or(9)));
            }
        }
        Ok((w, v))
    }
    pub fn main() {
        println!("{:?}", go(It(vec!["ab", "k", "x", "workspace"])));
    }
}
mod function_in_struct {
    struct Pk<'a>(&'a u8);
    struct St<'a> {
        d: &'a [Pk<'a>],
        n: u8,
    }
    impl<'a> St<'a> {
        fn reset(&mut self, d: &'static [Pk<'static>]) {
            self.d = d;
        }
    }
    struct Par<'a, F> {
        p: &'a mut St<'static>,
        h: Option<F>,
    }
    impl<F> Par<'_, F> {
        fn reset_with(&mut self, d: &'static [Pk<'static>]) {
            self.p.reset(d)
        }
    }
    impl<'a, F> Par<'a, F>
    where
        F: FnMut(bool, &[u8]) -> u8,
    {
        fn read(&mut self) -> u8 {
            let mut n = self.p.n;
            if let Some(h) = self.h.as_mut() {
                n += h(true, &[1, 2]);
            }
            n
        }
    }
    type PR<'a> = Par<'a, fn(bool, &[u8]) -> u8>;
    fn status(r: &mut PR<'_>) -> u8 {
        let n = r.read();
        r.reset_with(&[Pk(&1)]);
        n
    }
    struct RP<'a> {
        inner: PR<'a>,
    }
    impl RP<'_> {
        fn go(&mut self) -> u8 {
            let n = self.inner.read();
            self.inner.reset_with(&[Pk(&1), Pk(&2)]);
            n + status(&mut self.inner)
        }
    }
    pub fn main() {
        let mut s = St { d: &[], n: 3 };
        let mut r = RP {
            inner: Par {
                p: &mut s,
                h: Some(|b, d| if b { d.len() as u8 } else { 0 }),
            },
        };
        println!("{}", r.go());
        println!("{} {}", s.d.len(), s.d[0].0);
    }
}
mod converted {
    trait Convert<T> {
        fn convert(&self) -> T;
    }
    impl<T: Copy> Convert<T> for T {
        fn convert(&self) -> T {
            *self
        }
    }
    impl<'a, T> Convert<*const T> for &'a T {
        fn convert(&self) -> *const T {
            *self
        }
    }
    impl<'a, T> Convert<*mut T> for &'a mut T {
        fn convert(&self) -> *mut T {
            &**self as *const T as *mut T
        }
    }
    impl<T> Convert<*const T> for *mut T {
        fn convert(&self) -> *const T {
            *self
        }
    }
    impl<T, U: Convert<*const T>> Convert<*const T> for Option<U> {
        fn convert(&self) -> *const T {
            self.as_ref()
                .map(|s| s.convert())
                .unwrap_or(std::ptr::null())
        }
    }
    impl<T, U: Convert<*mut T>> Convert<*mut T> for Option<U> {
        fn convert(&self) -> *mut T {
            self.as_ref()
                .map(|s| s.convert())
                .unwrap_or(std::ptr::null_mut())
        }
    }
    fn convert<T, U: Convert<T>>(u: &U) -> T {
        u.convert()
    }
    extern "C" fn cb<T>(_: *const T) -> i32 {
        5
    }
    type Cb = extern "C" fn(*const u8) -> i32;
    unsafe fn raw(a: *const i32, b: *const u8, c: Option<Cb>, d: *mut i32) -> i32 {
        let f = c.unwrap();
        (if a.is_null() { 0 } else { *a })
            + b as usize as i32 * 0
            + f(b)
            + if d.is_null() { 100 } else { *d }
    }
    macro_rules! call { ($p:ident ($($e:expr),*)) => ( $p($(convert(&$e)),*) ) }
    pub fn main() {
        let x = 7i32;
        let mut y = 8i32;
        let mut z = 9i32;
        let o: Option<&i32> = Some(&x);
        let c: Cb = cb::<u8>;
        unsafe {
            println!("{}", call!(raw(o, std::ptr::null::<u8>(), Some(c), &mut y)));
            println!(
                "{}",
                call!(raw(
                    Some(&x),
                    std::ptr::null_mut::<u8>(),
                    Some(c),
                    Some(&mut z)
                ))
            );
            println!("{}", call!(raw(&x, &1u8, Some(c), None::<&mut i32>)));
            println!(
                "{}",
                call!(raw(
                    Some(&mut z as &mut i32 as *mut i32 as *const i32),
                    &1u8,
                    Some(c),
                    None::<&mut i32>
                ))
            );
        }
    }
}
mod pointer_wanted {
    struct S {
        v: i32,
    }
    struct St<'a> {
        s: &'a mut S,
    }
    fn c(x: &St<'_>, to: *mut S) {
        unsafe { std::ptr::copy_nonoverlapping(x.s, to, 1) }
    }
    pub fn main() {
        let mut a = S { v: 3 };
        let mut b = S { v: 0 };
        let x = St { s: &mut a };
        c(&x, &mut b);
        println!("{}", b.v);
    }
}
mod converted_first {
    trait Convert<T> {
        fn convert(&self) -> T;
    }
    impl<T: Copy> Convert<T> for T {
        fn convert(&self) -> T {
            *self
        }
    }
    impl<'a, T> Convert<*const T> for &'a T {
        fn convert(&self) -> *const T {
            *self
        }
    }
    impl<'a, T> Convert<*mut T> for &'a mut T {
        fn convert(&self) -> *mut T {
            &**self as *const T as *mut T
        }
    }
    impl<T> Convert<*const T> for *mut T {
        fn convert(&self) -> *const T {
            *self
        }
    }
    impl<T, U: Convert<*const T>> Convert<*const T> for Option<U> {
        fn convert(&self) -> *const T {
            self.as_ref()
                .map(|s| s.convert())
                .unwrap_or(std::ptr::null())
        }
    }
    impl<T, U: Convert<*mut T>> Convert<*mut T> for Option<U> {
        fn convert(&self) -> *mut T {
            self.as_ref()
                .map(|s| s.convert())
                .unwrap_or(std::ptr::null_mut())
        }
    }
    fn convert<T, U: Convert<T>>(u: &U) -> T {
        u.convert()
    }
    struct Cb(i32);
    impl Cb {
        fn conf(&mut self, o: &mut i32) {
            *o = self.0;
        }
    }
    unsafe fn reset(o: *const i32) -> i32 {
        if o.is_null() {
            -1
        } else {
            *o
        }
    }
    fn go(c: Option<&mut Cb>) -> i32 {
        let mut opts = 3;
        let opts = c.map(|c| {
            c.conf(&mut opts);
            &mut opts
        });
        unsafe { reset(convert(&opts)) }
    }
    pub fn main() {
        println!("{} {}", go(None), go(Some(&mut Cb(8))));
    }
}
mod arms_to_pointer {
    trait Convert<T> {
        fn convert(&self) -> T;
    }
    impl<T: Copy> Convert<T> for T {
        fn convert(&self) -> T {
            *self
        }
    }
    fn convert<T, U: Convert<T>>(u: &U) -> T {
        u.convert()
    }
    extern "C" fn cb<T: Into<i32>>(a: i32) -> i32 {
        a + 1
    }
    type Cb = extern "C" fn(i32) -> i32;
    fn call(c: Cb) -> i32 {
        c(4)
    }
    fn g<T: Into<i32>>() -> i32 {
        call(convert(&cb::<T>))
    }
    fn p(v: Option<i32>) -> i32 {
        let p = match v.as_ref() {
            Some(v) => v,
            None => 0 as *const _,
        };
        let q = if let Some(v) = &v {
            v
        } else {
            std::ptr::null()
        };
        assert_eq!(p, q);
        if p.is_null() {
            -1
        } else {
            unsafe { *p }
        }
    }
    const fn table() -> [u32; 256] {
        let mut t = [0u32; 256];
        let mut i = 0;
        while i < 256 {
            let mut c = i as u32;
            let mut k = 0;
            while k < 8 * 512 {
                c = if c & 1 != 0 {
                    0xedb88320 ^ (c >> 1)
                } else {
                    c >> 1
                };
                k += 1;
            }
            t[i] = c;
            i += 1;
        }
        t
    }
    const T: [u32; 256] = table();
    pub fn main() {
        println!("{} {} {} {}", g::<u8>(), p(Some(3)), p(None), T[7]);
    }
}
mod private_trait_passed_over {
    mod other {
        pub trait Pool {
            fn len(&self) -> usize;
            fn first_of(&self) -> usize {
                0
            }
        }
        impl<const K: usize> Pool for [usize; K] {
            fn len(&self) -> usize {
                K
            }
        }
    }
    mod near {
        pub trait Pool {
            fn len(&self) -> usize;
        }
        impl<const K: usize> Pool for [usize; K] {
            fn len(&self) -> usize {
                K + 100
            }
        }
        pub fn near() {
            let a = [0, 4];
            println!("{}", a.len());
            for e in &a {
                crate::private_trait_passed_over::put(e * 100 + 3);
            }
        }
    }
    fn put<T: std::fmt::Debug>(t: T) {
        print!("{t:?} {} ", std::any::type_name::<T>());
    }
    pub fn main() {
        let a = [0, 4];
        put(a.len());
        for &e in &a {
            put(e * 100 + 3i32);
        }
        println!();
        near::near();
    }
}
mod generics_of_one_name {
    struct V<K>(K);
    impl<K> V<K> {
        fn a<V>(&self, v: V) -> V {
            let _ = &self.0;
            v
        }
    }
    trait T {
        fn b<X>(self, x: X) -> X;
    }
    impl<K> T for V<K> {
        fn b<V>(self, v: V) -> V {
            v
        }
    }
    struct M;
    impl M {
        fn c<M: Copy>(&mut self, m: M) -> M {
            let _: &mut Self = self;
            m
        }
        fn d<M>(self: &Self, m: M) -> M {
            m
        }
    }
    pub fn main() {
        println!("{} {} {} {}", V(1).a(2), V(1).b("x"), M.c(3u8), M.d(4));
    }
}
mod loop_over_a_later_type {
    pub fn main() {
        let mut last = None;
        for i in 0..3 {
            if let Some(g) = last.take() {
                for e in g {
                    assert!(e != i && i32::abs(e - i) >= 1);
                    println!("{e}");
                }
            }
            last = Some(vec![i, i + 5]);
        }
        let mut w = None;
        loop {
            if let Some(g) = w {
                for mut e in g {
                    e += 1u8;
                    print!("{e} ");
                }
                break;
            }
            w = Some([1u8, 2]);
        }
        println!();
    }
}
fn main() {
    println!("named_before_bound");
    named_before_bound::main();
    println!("bound_before_own");
    bound_before_own::main();
    println!("compared_before_known");
    compared_before_known::main();
    println!("function_in_struct");
    function_in_struct::main();
    println!("converted");
    converted::main();
    println!("pointer_wanted");
    pointer_wanted::main();
    println!("converted_first");
    converted_first::main();
    println!("arms_to_pointer");
    arms_to_pointer::main();
    println!("private_trait_passed_over");
    private_trait_passed_over::main();
    println!("generics_of_one_name");
    generics_of_one_name::main();
    println!("loop_over_a_later_type");
    loop_over_a_later_type::main();
}
