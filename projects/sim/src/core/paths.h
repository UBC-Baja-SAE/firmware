#pragma once

#include <string>

// Returns <exe dir>/data/<sub>/ when it exists (packaged build), otherwise
// `fallback` (the source-tree path CMake bakes in for dev builds).
// Always ends with a '/', as SetChronoDataPath / SetVehicleDataPath expect.
std::string ResolveDataDir(const char* sub, const std::string& fallback);
