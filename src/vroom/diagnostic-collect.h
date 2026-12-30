/*
 * diagnostic-collect.h: what the layers said during a job, as the library's
 * diagnostics.
 *
 * Purpose: the engine's records with their locations looked up, and what a
 * layer without an engine gives to a sink.
 * Boundary: reads and changes nothing of either; which messages there are was
 * decided before.
 */
#ifndef VCC_VROOM_DIAGNOSTIC_COLLECT_H
#define VCC_VROOM_DIAGNOSTIC_COLLECT_H

#include <string_view>

#include "common/message.h"
#include "diag/diag.h"
#include "port/sync.h"
#include "vroom/diagnostic.h"
#include "vroom/storage.h"

namespace vroom
{

/* the engine must still be open: the locations are its unit's */
void records_collect(const diag::Engine &engine, Diagnostics &diagnostics);

Severity severity_of(common::MessageLevel level);

/* The messages of the layers without an engine, as they come.  The first line
   of a text is the message, each other one a note.  Threads may share it */
class MessageCollector
{
  public:
    /* `id`: what a message has that comes with none */
    explicit MessageCollector(std::string_view its_id = {}) : id(its_id)
    {
    }
    MessageCollector(const MessageCollector &) = delete;
    MessageCollector &operator=(const MessageCollector &) = delete;

    const common::MessageSink &sink() const
    {
        return taker;
    }
    /* before a layer runs: a warning is an error; a message without a place is
       about the source as a whole */
    void warnings_refuse()
    {
        warnings_refused = true;
    }
    void source_blame()
    {
        about_source = true;
    }
    /* once no layer runs */
    bool has_error() const
    {
        return error_heard;
    }
    void give(Diagnostics &diagnostics) const;

  private:
    static void take(void *context, const common::Message &message);

    common::MessageSink taker = {.context = this, .take = take};
    std::string_view id;
    bool warnings_refused = false, about_source = false, error_heard = false;
    port::Mutex mutex = PORT_MUTEX_INIT;
    Storage storage;
    List<Diagnostic> heard; /* notes behind what they explain */
};

} // namespace vroom
#endif
