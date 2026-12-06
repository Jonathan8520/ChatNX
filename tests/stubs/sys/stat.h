// POSIX mkdir takes a mode; MinGW's takes only a path. Pull in the real header,
// then, on Windows only, adapt the signature so project code calling
// mkdir(path, 0777) builds. Linux and macOS already have the two-argument form.
#pragma once
#include_next <sys/stat.h>
#ifdef _WIN32
#define mkdir(path, mode) mkdir(path)
#endif
