// const { } is evaluated where its value is not asked for, too.
const X: u32 = if true { 1 } else { const { panic!() } };
const Y: bool = true || const { panic!() };
const Z: u32 = if false { const { panic!() } } else { 2 };

fn main() {}
