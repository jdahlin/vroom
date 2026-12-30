/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* rust-run-flags: -Coverflow-checks=on */
/* Where a call or a panic is, if a part of it is in parentheses: they are of it. */
use std::panic::Location;
#[track_caller]
fn l() -> u32 {
    Location::caller().column()
}
#[track_caller]
fn g(_: u32) -> fn(u32) -> u32 {
    fn k(_: u32) -> u32 {
        0
    }
    show(Location::caller());
    k
}
struct S(fn() -> u32);
fn show(at: &Location) {
    println!("{}:{}", at.line(), at.column());
}

fn main() {
    println!("{} {} {}", (l)(), (l)(), { (l) }());
    (g)(1)(2);
    g(1)(2);
    (g(3))(3);
    ((g)(4))(5);
    std::panic::set_hook(Box::new(|i| show(i.location().unwrap())));
    let z = std::hint::black_box(0i32);
    let v = [1i32];
    let t = |f: fn(i32, [i32; 1])| {
        let _ = std::panic::catch_unwind(|| f(z, v));
    };
    t(|z, _| {
        let _ = (1 + z) / z;
    });
    t(|z, _| {
        let _ = (1 + z).pow(2) / z;
    });
    t(|z, v| {
        let _ = (v)[(z + 1) as usize];
    });
    t(|z, v| {
        let _ = (v[0] - 1 + z) / z + 1;
    });
    t(|z, _| {
        let _ = ((z) + i32::MAX) + 1;
    });
    t(|z, _| {
        let mut a = 1;
        (a) /= z;
        let _ = a;
    });
    t(|z, v| {
        let _ = v[1..][(z) as usize] + (v[0] / (z));
    });
    t(|z, v| {
        let w = [v];
        let _ = (w[0])[(z + 3) as usize];
        let _ = ((1) / z);
    });
    t(|z, _| {
        let _ = (1 / z);
    });
    t(|_, _| {
        let _: i32 = (None.unwrap());
    });
    t(|_, _| {
        let _: i32 = (None::<i32>).expect("a");
    });
    let _ = S(l).0();
}
