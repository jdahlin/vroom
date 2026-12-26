/* rust-run-needs: core newer */
/* the lint unreachable_patterns, and what is known to have no value */
#![deny(unreachable_patterns)]

enum Void {}

fn numbers(a: u8, b: usize) {
    match a {
        0..=9 => {}
        5 => {}
        3..=12 => {}
        1 | 200 | 1 => {}
        _ => {}
        7 => {}
    }
    match b {
        0..=5 => {}
        6.. => {}
    }
    match b {
        0..=usize::MAX => {}
    }
}

fn pairs(a: (bool, Option<bool>)) {
    match a {
        (true, _) => {}
        (_, Some(true)) => {}
        (true | false, None | Some(true | false)) => {}
    }
    if let (_, _) | (true, None) = a {}
    let (b, (_ | Some(_))) = a;
    numbers(b as u8, 0);
}

fn text(a: &str, guard: bool) {
    match a {
        "a" => {}
        "b" if guard => {}
        "b" => {}
        "a" => {}
        _ => {}
    }
}

fn empty(a: Result<u32, Void>, b: &Result<u32, Void>, c: Void) {
    let Ok(_) = a;
    match b {
        Ok(_) => {}
    }
    match c {
        _ => {}
    }
}

fn main() {
    pairs((true, None));
    text("a", true);
    if false {
        empty(Ok(1), &Ok(2), loop {});
    }
}
