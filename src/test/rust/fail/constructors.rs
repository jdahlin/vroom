// Constructors as functions, given what they do not take.
struct Metres(f64);
struct Named {
    x: i32,
}

fn main() {
    let f: fn(i32) -> Metres = Metres;
    let g: fn(f64, f64) -> Metres = Metres;
    let h = Named;
    Metres;
}
