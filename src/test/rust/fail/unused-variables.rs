/* rust-run-needs: core newer */
/* the lints unused_variables, unused_assignments and unused_mut, and where they
   are asked for */
#![deny(unused_variables)]

struct Pair {
    first: u32,
    second: u32,
}

fn parameters(used: u32, unused: u32, _said: u32) -> u32 {
    used
}

fn assigned() {
    let mut count = 1;
    count += 1;
    let late;
    late = 2;
}

#[deny(unused_assignments, unused_mut)]
fn values(mut given: u32) -> u32 {
    given = 3;
    let mut never_changed = given;
    let mut twice = 1;
    twice = never_changed;
    twice
}

fn patterns(pair: Pair, of: Option<u32>) -> u32 {
    let Pair { first, second } = pair;
    if let Some(inner) = of {}
    match of {
        Some(value) => 1,
        None => first,
    }
}

fn closures(outer: u32) -> u32 {
    let add = |a: u32, b: u32| a + outer;
    add(1, 2)
}

#[allow(unused_variables)]
mod quiet {
    pub fn f(a: u32) {
        let b = 1;
    }
    #[warn(unused_variables)]
    pub fn warned(a: u32) {}
    #[deny(unused_variables)]
    pub fn loud(a: u32) {}
}

fn main() {
    parameters(1, 2, 3);
    assigned();
    values(1);
    patterns(Pair { first: 1, second: 2 }, None);
    closures(1);
    quiet::f(1);
    quiet::warned(1);
    quiet::loud(1);
    let mut read_in_loop = 0;
    while read_in_loop < 3 {
        read_in_loop += 1;
    }
    let mut only_changed = 0;
    loop {
        only_changed += 1;
        break;
    }
}
