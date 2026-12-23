/* cxx-run-flags: -std=c++20 -fsema2 -fexceptions */
/* [except.spec]: what a statement expression's try-block may throw */
void may();
void none() noexcept;

int main()
{
    bool some = noexcept(({
        try {
            may();
        } catch (int) {
        }
        1;
    }));
    bool handler = noexcept(({
        try {
            none();
        } catch (...) {
            may();
        }
        1;
    }));
    bool all = noexcept(({
        try {
            may();
        } catch (...) {
        }
        1;
    }));
    if (some || handler || !all)
        return 1;
    return 0;
}

void may() {}
void none() noexcept {}
