// Minimal assertion helper shared by the native test binaries. Each binary
// prints one line per check and exits non-zero if any failed, so run.sh can
// report per-suite results without a test framework dependency.
#pragma once
#include <cstdio>
#include <initializer_list>
#include <string>

namespace check {

inline int g_total = 0;
inline int g_failed = 0;

// All suites share one process, so each resets the counters before it starts.
inline void reset() { g_total = 0; g_failed = 0; }

// Output is flushed after every line: if a suite crashes, the transcript still
// shows exactly which check it died on.
inline void section(const char* title) { printf("\n  %s\n", title); fflush(stdout); }

// `note` is shown only on failure, unless `always` is set — handy for printing
// the value a check actually observed (dimensions, decoded text, ...).
inline void is(const char* what, bool cond, const std::string& note = "", bool always = false) {
    ++g_total;
    if (!cond) ++g_failed;
    printf("    %-52s %s", what, cond ? "ok  " : "FAIL");
    if (!note.empty() && (always || !cond)) printf("  %s", note.c_str());
    printf("\n");
    fflush(stdout);
}

// Builds a std::string from raw byte values, so tests can hold NULs and
// non-UTF-8 bytes that a C string literal cannot express.
inline std::string bytes(std::initializer_list<int> vals) {
    std::string s;
    for (int v : vals) s.push_back((char)(unsigned char)v);
    return s;
}

inline int report(const char* suite) {
    printf("\n  %s: %d/%d %s\n", suite, g_total - g_failed, g_total,
           g_failed ? "*** FAILURES ***" : "passed");
    return g_failed ? 1 : 0;
}

}  // namespace check
