#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace vt {
// Absolute local paths only. Inspection failures other than absence fail
// closed.
bool hasReparsePoint(const std::filesystem::path &path);
bool ensureConflictDirectory(const std::filesystem::path &path,
                             std::string &error);
bool verifyPrivateFile(const std::filesystem::path &path, std::string &error);
bool readPrivateFile(const std::filesystem::path &path, std::string &bytes,
                     std::string &error);
bool writePrivateFileAtomic(const std::filesystem::path &path,
                            std::string_view bytes, std::string &error);
} // namespace vt
