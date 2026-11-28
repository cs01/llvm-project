# trapped STATUS ERRFILE: did a Safe C build stop at a failed check? It traps (SIGTRAP 133 on arm64,
# SIGILL 132 on x86) and printed "panicked at"/"panicked in" first. The message is what tells it from
# libc: macOS 26 malloc also traps (133) on a double free, so a status alone would call a missed
# double free stopped. Not 134 (SIGABRT): older macOS malloc aborts on a double free.
# Sourced by every shell judge; corpus/check.ts and holes/blind/run.ts check the same.
trapped() { { [ "$1" = 133 ] || [ "$1" = 132 ]; } && grep -q "^panicked " "$2" 2>/dev/null; }
