// ---------------------------------------------------------------------------
//  HARNESS-ONLY prelude.  Compiles the std library with _WIN32 *undefined* and
//  only then flips the Win64 preprocessor state that Geode / cocos2d / GD need.
//
//  Why: libstdc++'s <bits/fs_path.h> sets
//      #if defined(_WIN32) -> _GLIBCXX_FILESYSTEM_IS_WINDOWS 1
//  which makes std::filesystem::path::value_type == wchar_t while
//  std::ofstream stays char-based.  MSVC ships a wchar_t ofstream overload, so
//  the pattern `std::ofstream f(fs::path, ...)` is correct and portable on the
//  real toolchain; it just cannot be *type-checked* by GCC in Windows mode.
//  Pre-including the affected headers locks in the char-based definitions, so
//  the rest of the TU still sees a genuine Windows target.
// ---------------------------------------------------------------------------
#pragma once

#include <fstream>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <ostream>
#include <istream>
#include <chrono>
#include <thread>
#include <mutex>
#include <string>
#include <ctime>
#include <cstdio>
#include <csignal>
#include <cstdlib>

// MSVC CRT aliases the harness cannot get from glibc
inline FILE* _popen(char const* c, char const* m) { return ::popen(c, m); }
inline int   _pclose(FILE* f) { return ::pclose(f); }
inline int   localtime_s(std::tm* out, std::time_t const* t) { return ::localtime_r(t, out) ? 0 : 1; }
inline int   gmtime_s(std::tm* out, std::time_t const* t) { return ::gmtime_r(t, out) ? 0 : 1; }

// Now switch the translation unit into Win64 target mode.
#ifndef _WIN32
#  define _WIN32 1
#endif
#ifndef _WIN64
#  define _WIN64 1
#endif
