// The in-binary regression suite run by `WarWind-SDL3 --verify-diff`.
//
// Each case compares the port with reference values captured from the original WW.EXE by a QEMU
// check (checks/ww1/check-*.py), so the suite runs without launching QEMU or WW.EXE.
#pragma once

#include <filesystem>
#include <ostream>

namespace ww1 {

// Runs every case, reports each to `out`, and returns the number of failures.
int run_verify_diff(std::ostream& out, const std::filesystem::path& data_directory);

}  // namespace ww1
