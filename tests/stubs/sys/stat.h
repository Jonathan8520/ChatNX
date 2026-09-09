// POSIX mkdir takes a mode; MinGW's takes only a path. Pull in the real header,
// then adapt the signature so project code calling mkdir(path, 0777) builds.
#pragma once
#include_next <sys/stat.h>
#define mkdir(path, mode) mkdir(path)
