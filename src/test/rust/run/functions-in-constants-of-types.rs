/* rust-run-edition: 2018 */
/* A function in a constant of a type has its own `impl Trait`s and parameters,
   what is `Self` in a `*mut` uses all parameters, and a macro's rule for a type
   is left where what is given begins none
   (reference.types.impl-trait, .subtyping.variance, .macros.decl.meta). */
use std::marker::PhantomData;

trait Sized2 {
    type Bytes;
    const LENGTH: usize;
}

impl Sized2 for () {
    type Bytes = [u8; {
        #[allow(dead_code)]
        fn pass(i: impl Sized) -> impl Sized {
            i
        }
        3
    }];
    const LENGTH: usize = 3;
}

type Bytes = [u8; {
    #[allow(dead_code)]
    fn pass(i: impl Sized) -> impl Sized {
        i
    }
    4
}];

struct List<'a, 'b>(PhantomData<*mut Self>, PhantomData<(&'a u8, &'b u8)>);
#[allow(dead_code)]
struct Only<'a, T>(PhantomData<*mut Self>);

macro_rules! what {
    ($t:ty) => {
        "a type"
    };
    (impl $t:ident;) => {
        "an impl"
    };
    (async) => {
        "a word"
    };
}
macro_rules! rules {
    (impl $t:ty;) => {
        "an impl of a type"
    };
}
macro_rules! implement {
    ($t:ty) => {
        rules! { impl $t; }
    };
}

fn main() {
    let a: <() as Sized2>::Bytes = [1; 3];
    let b: Bytes = [1; 4];
    println!("{} {} {}", a.len(), <()>::LENGTH, b.len());
    let _ = List(PhantomData, PhantomData);
    println!("{} {}", what!(u8), implement!(u8));
}
