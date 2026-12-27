/* rust-fail-flags: --deny=while-true --forbid redundant_semicolons */
#![allow(unused_variables, dead_code)]

enum Color {
    Red,
    Green,
}

fn main() {
    while true {
        break;
    }
    let _a = 1;;
    #[allow(while_true)]
    while true {
        break;
    }
    match Color::Green {
        Red => {}
    }
}
