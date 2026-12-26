/* rust-run-needs: core newer */
/* the lint unreachable_code: only what is first behind what never ends */
#![allow(unused)]
#![deny(unreachable_code)]

fn takes(a: u32, b: u32) -> u32 {
    a + b
}

fn statement() -> u32 {
    return 1;
    takes(1, 2);
    takes(1, 2)
}

fn argument() -> u32 {
    takes(return 1, 2)
}

fn call() -> u32 {
    takes(1, return 1)
}

fn branches(a: bool) -> u32 {
    if a {
        return 1;
    } else {
        return 2;
    }
    3
}

fn one_branch(a: bool) -> u32 {
    if a {
        return 1;
    }
    3
}

fn arms(a: Option<u32>) -> u32 {
    match a {
        Some(n) => return n,
        None => loop {},
    }
    3
}

fn condition() {
    if { return } {
        takes(1, 2);
    }
}

fn endless() {
    loop {
        if takes(1, 2) == 4 {
            break;
        }
    }
    takes(1, 2);
    loop {}
    takes(1, 2);
}

fn short(a: bool) -> bool {
    let b = a && return false;
    b
}

fn labeled() -> u32 {
    'a: {
        break 'a 1;
    };
    let inner = || {
        return 1;
        2
    };
    inner()
}

fn operand() -> u32 {
    takes(1, 2) == return 2;
    1
}

fn main() {}
