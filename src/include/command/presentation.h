/*
 * presentation.h: how a command wants its diagnostics shown.
 *
 * Purpose: the look that the options of clang's command line choose, kept apart
 * from which diagnostics there are (vroom::DiagnosticOptions), so that a job and
 * its cached result do not depend on it.
 * Boundary: choices alone.  Whether a stream is a terminal is not asked here.
 */
#ifndef VCC_COMMAND_PRESENTATION_H
#define VCC_COMMAND_PRESENTATION_H

#include <stdint.h>
#include <string_view>

namespace command
{

enum class DiagnosticFormat : uint8_t { Text, Json, Sarif };
enum class DiagnosticStyle : uint8_t { Vroom, Clang, Narrated };
enum class ColorChoice : uint8_t { ByTerminal, Always, Never };
/* what lines and arrows are drawn with */
enum class DrawingCharacters : uint8_t { Ascii, Unicode };

struct Presentation {
    DiagnosticFormat format = DiagnosticFormat::Text;
    DiagnosticStyle style = DiagnosticStyle::Vroom;
    ColorChoice color = ColorChoice::ByTerminal;
    DrawingCharacters characters = DrawingCharacters::Ascii;
    bool source_lines = true;    /* the line, and a caret under the place */
    bool groups = true;          /* [-Wgroup] */
    bool locations = true;       /* FILE:LINE:COLUMN: in front */
    bool columns = true;         /* ... with the column */
    bool whole_paths = false;    /* files from the root of the file system */
    bool line_numbers = true;    /* beside the source lines */
    bool fixes_drawn = true;     /* a fix's text, under the line it changes */
    bool ids = false;            /* each message's stable name */
    bool fixes_as_lines = false; /* fix-it:"FILE":{...}:"TEXT" */
    bool fixes_as_patch = false;
    bool fixes_applied = false; /* to the source files */
    /* files that get them as well; empty: none */
    std::string_view sarif_path, html_path;
};

} // namespace command
#endif
