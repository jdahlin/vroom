/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
// Destructors of what closures keep, of types with closures in them.
#![allow(dead_code, unused)]
mod captured_generic {
    struct Loud(u8);
    impl Drop for Loud {
        fn drop(&mut self) {
            print!("drop{} ", self.0);
        }
    }
    struct G<T, F: Fn(&T)>(F, T);
    fn a<K>(k: K) {
        let c = move || {
            let _ = &k;
        };
        c();
    }
    fn b<K>(k: K) {
        let c = move |x: &K| {
            let _ = (&k, x);
        };
        let _d = c;
    }
    fn e<K>(k: K) {
        let _s = G(
            move |_| {
                let _ = &k;
            },
            1u8,
        );
        print!("e ");
    }
    pub fn main() {
        a(Loud(1));
        b(Loud(2));
        e(Loud(3));
        println!();
        let v: Vec<Box<dyn Fn()>> = {
            fn m<K: 'static>(k: K) -> Box<dyn Fn()> {
                Box::new(move || {
                    let _ = &k;
                })
            }
            vec![m(Loud(4))]
        };
        drop(v);
        println!();
    }
}
mod guard_with_closure {
    use std::ops::{Deref, DerefMut};
    struct Guard<T, F: FnMut(&mut T)> {
        f: F,
        v: T,
    }
    fn guard<T, F: FnMut(&mut T)>(v: T, f: F) -> Guard<T, F> {
        Guard { f, v }
    }
    impl<T, F: FnMut(&mut T)> Deref for Guard<T, F> {
        type Target = T;
        fn deref(&self) -> &T {
            &self.v
        }
    }
    impl<T, F: FnMut(&mut T)> DerefMut for Guard<T, F> {
        fn deref_mut(&mut self) -> &mut T {
            &mut self.v
        }
    }
    impl<T, F: FnMut(&mut T)> Drop for Guard<T, F> {
        fn drop(&mut self) {
            println!("drop");
            (self.f)(&mut self.v);
        }
    }
    struct N(u32);
    impl N {
        fn reset(&mut self) {
            self.0 = 0;
        }
        fn see(&self) {}
    }
    fn a(n: &mut N) {
        let s = guard(n, |s| s.reset());
        s.see();
    }
    struct T<K>(N, K);
    impl<K> T<K> {
        fn a(&mut self) {
            let s = guard(self, |s| s.0.reset());
            s.0.see();
        }
        fn b(&mut self) {
            let _s = guard(self, |s| s.0.reset());
        }
    }
    fn b<K>(n: &mut N, _: K) {
        let _s = guard(n, |s| s.reset());
    }
    pub fn main() {
        let mut n = N(5);
        a(&mut n);
        println!("{}", n.0);
        n.0 = 4;
        b(&mut n, 3u8);
        println!("{}", n.0);
        let mut t = T(N(4), 1);
        t.a();
        println!("{}", t.0 .0);
        t.0 .0 = 3;
        t.b();
        println!("{}", t.0 .0);
    }
}
mod guard_in_generic {
    struct G<T, F: FnMut(&mut T)>(F, T);
    impl<T, F: FnMut(&mut T)> Drop for G<T, F> {
        fn drop(&mut self) {
            print!("drop ");
        }
    }
    struct N<K>(K);
    impl<K> N<K> {
        fn a(&mut self) {
            let _s = G(
                |s: &mut &mut Self| {
                    let _ = s;
                },
                self,
            );
        }
        fn b(&mut self) {
            let _s = G(|_| (), self);
        }
        fn c(&self) {
            let _s = G(|_| (), 5);
        }
        fn d(&self) {
            let _s = G(|_| (), self);
        }
    }
    fn f<K>(n: &mut N<K>) {
        let _s = G(|_| (), n);
    }
    fn g<K>(k: K) {
        let _s = G(|_| (), k);
    }
    pub fn main() {
        let mut n = N(4);
        n.a();
        println!("a");
        n.b();
        println!("b");
        n.c();
        println!("c");
        n.d();
        println!("d");
        f(&mut n);
        println!("f");
        g(7);
        println!("g");
    }
}
fn main() {
    println!("captured_generic");
    captured_generic::main();
    println!("guard_with_closure");
    guard_with_closure::main();
    println!("guard_in_generic");
    guard_in_generic::main();
}
