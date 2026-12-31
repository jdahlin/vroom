/*
 * output.h: what a compiler's program writes, and what it was given to read.
 *
 * Purpose: the streams of one command and its own messages on them, the same
 * for v++ and vrustc.
 * Boundary: what the words mean and how a source's messages look is their front
 * ends' (command/); a program adds its own to this class.
 */
#ifndef VCC_BIN_DRIVER_OUTPUT_H
#define VCC_BIN_DRIVER_OUTPUT_H

#include <string_view>

#include "command/messages.h"
#include "common/buffer.h"
#include "vroom/invocation.h"

namespace driver
{

/* descriptors, open for as long as the command runs */
struct Streams {
    int input = 0, output = 1, error = 2;
};

class Output
{
  public:
    /* `program`: argv[0]; `unnamed`: what one without it is called */
    Output(const Streams &the_streams, std::string_view program,
           std::string_view unnamed, command::ColorChoice color);

    /* a command's own messages, those of no source */
    void say(const vroom::Diagnostics &diagnostics);
    void write(int stream, const void *bytes, size_t size);
    /* (these release the text) */
    void answer(common::Buffer &text);
    void tell(common::Buffer &text);
    void answer(const void *bytes, size_t size)
    {
        write(streams.output, bytes, size);
    }
    void tell(const void *bytes, size_t size)
    {
        write(streams.error, bytes, size);
    }
    /* false: a stream took not all (a full disk, a closed pipe) */
    bool all_written() const
    {
        return is_whole;
    }

  protected:
    command::Surface surface;

  private:
    Streams streams;
    bool is_whole = true;
};

/* "-" is a given file, which this process has on its standard input */
void standard_input_give(vroom::Invocation &invocation, int stream);

/* as clang's */
int exit_status(vroom::Status status);

} // namespace driver
#endif
