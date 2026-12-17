#pragma once
#include <cstdio>
#include <unistd.h>
inline int _fileno(FILE* f) { return fileno(f); }
inline int _isatty(int fd) { return isatty(fd); }
