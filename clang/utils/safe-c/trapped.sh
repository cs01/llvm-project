# trapped STATUS: did a Safe C build stop at a failed check? SIGTRAP (133, arm64 brk) or SIGILL (132, x86 ud2).
# Not 134 (SIGABRT): macOS malloc aborts on a double free, so an abort would hide one.
# Sourced by every shell judge; corpus/check.ts checks the same two signals by name.
trapped() { [ "$1" = 133 ] || [ "$1" = 132 ]; }
