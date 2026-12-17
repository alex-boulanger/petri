#pragma once

// App version. The Makefile passes PETRI_VERSION from the VERSION file at the
// repo root (plus the git commit for untagged builds); a build without it
// reports "dev".
#ifndef PETRI_VERSION
#define PETRI_VERSION "dev"
#endif

namespace petri {
constexpr const char* kVersion = PETRI_VERSION;
}
