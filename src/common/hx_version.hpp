#pragma once
// Source unique de vérité pour la version HEXAL (injectée par CMake depuis VERSION).

#if defined(__has_include)
#  if __has_include("hx_version_gen.hpp")
#    include "hx_version_gen.hpp"
#  endif
#endif

#ifndef HEXAL_VERSION_STR
#define HEXAL_VERSION_MAJOR 3
#define HEXAL_VERSION_MINOR 0
#define HEXAL_VERSION_PATCH 2
#define HEXAL_VERSION_STR   "3.0.2"
#define HEXAL_VERSION_WIDE  L"3.0.2"
#define HEXAL_VERSION_SHORT "3.0"
#define HEXAL_VERSION_SHORT_WIDE L"3.0"
#define HEXAL_VERSION_COMMA 3,0,2,0
#define HEXAL_VERSION_FILE_STR "3.0.2.0"
#define HEXAL_ABI_VERSION   200
#endif
