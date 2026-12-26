/* ranges of floats, a trait's constant, and alternatives inside others */
trait Zero {
    const ZERO: Self;
}
impl Zero for usize {
    const ZERO: usize = 0;
}

const TOP: f32 = 4.5;

fn at(x: f32) -> u8 {
    match x {
        ..-1.0 => 0,
        -1.0..=0.0 => 1,
        0.0..TOP => 2,
        TOP => 3,
        5.0.. => 4,
        _ => 5,
    }
}

fn named(s: &str) -> &str {
    match s {
        x @ "a" | (x @ "b" | x @ "c") => x,
        _ => "none",
    }
}

fn main() {
    assert!(at(-2.0) == 0 && at(-1.0) == 1 && at(-0.0) == 1);
    assert!(at(4.0) == 2 && at(4.5) == 3 && at(4.75) == 5);
    assert!(at(1.0 / 0.0) == 4 && at(0.0 / 0.0) == 5);
    assert!(match 0usize { Zero::ZERO => true, _ => false });
    assert!(named("c") == "c" && named("d") == "none");
    let (Ok(n) | (Err(n) | Ok(n))) = Err::<u8, u8>(3);
    assert!(n == 3);
}
