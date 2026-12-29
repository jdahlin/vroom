// [basic.start.dynamic]/2: what a unit imports is initialized before it, once (an inline variable's place among
// the others is not specified)
import second;
import log;
int own = note(b + 10);
int main() {
    if (count != 5) return count + 10;
    const int order[] = {1, 3, 10, 20};
    int next = 0;
    int inline_ones = 0;
    for (int i = 0; i < count; i++) {
        if (events[i] == 2)
            inline_ones++;
        else if (events[i] != order[next++])
            return 1;
    }
    if (inline_ones != 1 || next != 4) return 2;
    if (a != 1 || shared != 2 || own != 20) return 3;
    return 0;
}
