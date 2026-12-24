// Patterns of arrays and slices (reference.patterns.slice).
fn first(x: &[i32]) {
    let [a, ..] = x;
}

fn few(x: &[i32]) -> i32 {
    match x {
        [] => 0,
        [_] => 1,
        [_, _, _, ..] => 2,
    }
}

fn some(x: [bool; 2]) -> i32 {
    match x {
        [true, _] => 0,
        [_, true] => 1,
    }
}

fn whole(x: &[i32]) {
    match *x {
        [a @ ..] => {}
    }
}

fn all(x: &[i32]) -> i32 {
    match x {
        [] => 0,
        [_] => 1,
        [a, .., b] => a + b,
    }
}

fn main() {
    let [a, b] = [1, 2, 3];
    let [a, b, .., c] = [1, 2];
    let [a] = 5;
}
