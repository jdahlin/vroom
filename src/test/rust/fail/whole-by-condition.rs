/* a closure's `if let` looks at the whole of what it matches, and takes it;
   `match` and `let` take the parts that their patterns name */
struct Loud(i32);
impl Drop for Loud {
    fn drop(&mut self) {}
}

fn by_condition() {
    let t = (Loud(1), Loud(2));
    let _c = || if let (_a, _) = t {};
    let _still = &t.1;
}

fn by_match() {
    let t = (Loud(1), Loud(2));
    let _c = || match t {
        (_a, _) => {}
    };
    let _still = &t.1;
    let _gone = &t.0;
}

fn by_let() {
    let t = (Loud(1), Loud(2));
    let _c = || {
        let (_, _b) = t;
    };
    let _still = &t.0;
    let _gone = &t.1;
}

fn main() {}
