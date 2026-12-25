// const { }: a value that is made when the program is compiled
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
#[derive(Clone, Copy)]
struct P {
    x: u8,
    y: u32,
}
const fn fact(n: u32) -> u32 {
    if n == 0 { 1 } else { n * fact(n - 1) }
}
struct Size<T>(T);
impl<T> Size<T> {
    fn bits(&self) -> usize {
        const { std::mem::size_of::<T>() * 8 }
    }
    const N: usize = const { 3 + 4 };
}
fn table<const N: usize>() -> [u32; N] {
    const {
        let mut t = [0; N];
        let mut i = 0;
        while i < N {
            t[i] = fact(i as u32);
            i += 1;
        }
        t
    }
}
fn same() -> &'static [i32] {
    const { &[1, 2, 3] }
}
fn borrowed() -> &'static u32 {
    &const { fact(5) }
}
fn checked<T>() -> u32 {
    const { assert!(std::mem::size_of::<T>() > 0) }
    5
}
macro_rules! twice {
    ($e:expr) => {
        $e + $e
    };
}
macro_rules! arr {
    ($e:expr; $n:expr) => {
        [$e; $n]
    };
}
static S: [Option<P>; 3] = [const { None }; 3];
const K: P = const { P { x: 1, y: fact(4) } };
fn pick(n: i32) -> i32 {
    let v = match n {
        0 => const { -5 },
        _ => const { 6 - 1 },
    };
    v + const { 7 }
}
fn main() {
    let a: [Option<D>; 2] = [const { None }; 2];
    println!("{} {}", a.len(), a[0].is_none());
    let mut c = [const { D(4) }; 2];
    c[1].0 = 9;
    println!("{} {}", c[0].0, c[1].0);
    let e: [D; 0] = [const { D(5) }; 0];
    println!("{}", e.len());
    println!(
        "{} {} {}",
        Size(1u16).bits(),
        Size([0u64; 3]).bits(),
        Size::<u8>::N
    );
    println!("{:?} {:?}", table::<6>(), table::<2>());
    println!("{:?} {} {}", same(), borrowed(), checked::<u64>());
    println!("{} {}", S.len(), K.y + K.x as u32);
    println!("{} {}", twice!(const { 4 }), arr!(const { 2u8 }; 3)[2]);
    println!("{} {}", pick(0), pick(1));
    let f = |n: u32| {
        n + const {
            let x = 5;
            x * 2
        }
    };
    println!("{}", f(1));
    {
        const { D(6) }
    };
    println!("dropped");
    let t = const { "text" };
    let g = const { |n: i32| n + 1 };
    println!("{} {}", t, g(3));
    let k: fn(u32) -> u32 = const { fact };
    println!("{}", k(3));
    if const { true } {
        println!("yes");
    }
    let h: &dyn Fn(i32) -> i32 = const { &|n| n * 2 };
    println!("{}", h(8));
}
