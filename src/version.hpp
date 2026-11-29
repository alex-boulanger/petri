#pragma once

// App version. The Makefile passes SPORE_VERSION from the VERSION file at the
// repo root (plus the git commit for untagged builds); a build without it
// reports "dev".
#ifndef SPORE_VERSION
#define SPORE_VERSION "dev"
#endif

namespace spore {
constexpr const char* kVersion = SPORE_VERSION;
}
