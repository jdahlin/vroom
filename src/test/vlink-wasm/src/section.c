/* __start_NAME and __stop_NAME that only the command line names: Emscripten exports the bounds of the section its
   EM_JS functions are in. */
__attribute__((used, section("notes"))) char note[] = "one note";
