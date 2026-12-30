/* rust-run-edition: 2018 */
/* what a macro matched stands where the grammar has one token: an ABI, a
   block behind `const`, a type in an attribute */
macro_rules! functions {
    ($abi:literal, $one:ident, $two:ident) => {
        extern $abi fn $one(a: i32) -> i32 {
            a + 1
        }
        type $two = extern $abi fn(i32) -> i32;
        unsafe extern $abi {}
    };
}
functions!("C", next, Next);

macro_rules! number {
    ($name:ident, $repr:ty, $b:block) => {
        #[repr($repr)]
        #[derive(Clone, Copy)]
        enum $name {
            A = 7,
        }
        impl $name {
            fn value(self) -> i32 {
                self as i32 + const $b
            }
        }
    };
}
number!(Small, u8, { 3 * 2 });

/* `>>=` ends the type, and its `=` is the rule's */
macro_rules! made {
    ($name:ident: $t:ty = $e:expr) => {
        let $name: $t = $e;
    };
}

/* a rule is given up where `impl` or `dyn` has no bound */
macro_rules! kind {
    ($t:ty) => {
        1
    };
    (impl &) => {
        2
    };
    (dyn [$($any:tt)*] Trait) => {
        3
    };
}

macro_rules! macro_rules {
    () => {
        struct Own(i32);
    };
}
macro_rules! {}

trait Take {
    type Item;
}
struct Holds;
impl Take for Holds {
    type Item = Holds;
}
trait Said {
    fn say(&self) -> i32 {
        9
    }
}
impl Said for Holds {}
fn taken<T: Take<Item:Said>>(of: T::Item) -> i32 {
    of.say()
}
fn taken_too<T: Take<Item::<>:Said>>(of: T::Item) -> i32 {
    of.say() + 1
}

struct Wrapped<T>(T);
/* before 2021 an object's type needs no `dyn`, in parentheses too */
fn object<'a>(of: &'a (Said + 'a)) -> i32 {
    of.say() + 2
}

union Either {
    a: i32,
    _b: f32,
}

fn main() {
    let f: Next = next;
    println!("{}", f(1));
    println!("{}", Small::A.value());
    made!(w: Wrapped<Wrapped<i32>>= Wrapped(Wrapped(4)));
    println!("{}", w.0.0);
    println!("{} {} {}", kind!(impl Said), kind!(impl &), kind!(dyn [a b] Trait));
    println!("{}", Own(5).0);
    println!("{} {}", taken::<Holds>(Holds), taken_too::<Holds>(Holds));
    println!("{}", object(&Holds));
    let t = (((1, 2),), 3);
    println!("{} {} {}", t. 0.0. 1, t.0. 0. 0, t./* */1);
    let u = Either { a: 6 };
    match u {
        Either { a: _ | _ } => println!("either"),
    }
    let p = &raw const w.0.0;
    /* (no memory is read) */
    let q = &raw const *p;
    println!("{}", unsafe { *q });
}
