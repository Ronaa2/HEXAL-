#pragma once

#include <string>

namespace hexal {

// Formats HEXAL source code with consistent 4-space block indentation,
// normalized spacing, and preserved comments.
std::string formaterSourceHexal(const std::string& source);

} // namespace hexal
