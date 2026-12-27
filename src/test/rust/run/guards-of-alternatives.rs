/* rust-run-edition: 2024 */
/* A guard runs for each alternative that matches, until it holds; what the arm
   takes, and what the guard made, belong to the one that did. */


struct Loud(u32);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("  drops {}", self.0);
    }
}

fn make(n: u32) -> Loud {
    println!("  makes {n}");
    Loud(n)
}

/* what is moved is moved only once the guard holds */
fn takes(pair: (Loud, Loud), wanted: u32) -> u32 {
    let mut tries = 0;
    let found = match pair {
        (x, _) | (_, x)
            if {
                tries += 1;
                x.0 == wanted
            } =>
        {
            println!("  has {}", x.0);
            x.0
        }
        _ => 0,
    };
    println!("  after {} tries", tries);
    found
}

/* the guard's temporaries go when it fails, and stay for the body else */
fn keeps(limit: u32) -> u32 {
    let mut n = 0;
    let found = match limit {
        _ | _ | _
            if let kept = make(n)
                && {
                    n += 1;
                    kept.0 >= limit
                } =>
        {
            println!("  body");
            n
        }
        _ => 100,
    };
    println!("  done");
    found
}

fn many(all: [(bool, u8); 5]) -> u32 {
    let mut n = 0;
    match all {
        [(_, 1) | (true, _), (_, 1) | (true, _), (_, 1) | (true, _), (_, 1) | (true, _), (_, 1) | (true, _)]
            if {
                n += 1;
                n == 32
            } =>
        {
            n
        }
        _ => n + 100,
    }
}

fn main() {
    println!("{}", takes((Loud(1), Loud(2)), 1));
    println!("{}", takes((Loud(1), Loud(2)), 2));
    println!("{}", takes((Loud(1), Loud(2)), 3));
    println!("{}", keeps(0));
    println!("{}", keeps(2));
    println!("{}", keeps(3));
    println!("{}", many([(true, 1); 5]));
    println!("{}", many([(false, 1); 5]));
}
