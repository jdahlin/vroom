/* in-process.cpp: v++ in the process of a test (in-process.h) */
#include "in-process.h"

#include <string_view>

#include "port/sync.h"
#include "../driver/process-line.h"
#include "program.h"
#include "vroom/kept.h"

namespace vxx
{

namespace
{
/* what every command has in common.  Never destroyed: a thread may still be
   compiling when the process ends */
struct Shared {
    driver::ProcessLine process;
    vroom::Session session{vroom::SessionOptions()};
};
Shared *shared = nullptr;
port::Once shared_once = PORT_ONCE_INIT;

void shared_make()
{
    shared = vroom::value_make<Shared>();
    driver::process_line_read(0, nullptr, shared->process);
}
} // namespace

int words_run(int count, const char *const *arguments, const TestPlace &place)
{
    port::once(&shared_once, shared_make);
    driver::ProcessLine own; /* its lists alone */
    for (int i = 0; i < count; i++)
        own.words.push_back(arguments[i]);
    command::CommandLine line = shared->process.line;
    line.words = own.words;
    if (place.directory)
        line.directory = place.directory;
    if (place.environment) {
        for (char **entry = place.environment; *entry; entry++) {
            const std::string_view text = *entry;
            const size_t equals = text.find('=');
            if (equals == std::string_view::npos)
                continue;
            own.environment.push_back({.name = {text.data(), equals},
                                       .value = {text.data() + equals + 1,
                                                 text.size() - equals - 1}});
        }
        line.environment = own.environment;
    }
    return program_run(
        line, {.streams = {.output = place.output, .error = place.error},
               .shared = place.is_alone ? nullptr : &shared->session,
               .boundary = place.boundary});
}

} // namespace vxx
