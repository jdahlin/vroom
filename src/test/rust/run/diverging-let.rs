// a `let` whose value never comes: the pattern need not say of what type
fn leaves(n: i32) -> i32 {
    match n {
        0 => {
            let _ = return 1;
        }
        1 => {
            let _: _ = return 2;
        }
        2 => {
            let _ = return 3 else { return 4 };
        }
        3 => {
            let (_ | _) = return 5;
        }
        4 => {
            let x: _ = return 6;
        }
        5 => {
            let _x = return 7;
        }
        6 => {
            let _x @ _ = return 8;
        }
        7 => {
            _ = return 9;
        }
        8 => {
            let (a, b): (i32, u8) = return 10;
        }
        9 => {
            let _: (i32, u8) = return 11;
        }
        10 => {
            let _ = loop {
                return 12;
            };
        }
        _ => {
            let _ = panic!("the last");
        }
    }
}
fn main() {
    for i in 0..12 {
        println!("{}", leaves(i));
    }
}
