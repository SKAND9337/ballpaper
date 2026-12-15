#pragma once
#include <filesystem>
#include <sys/types.h>
namespace ballpaper {
// The executable supplies a fixed destination. Parameterized here only so the
// filesystem and malformed-input behavior can be tested without privileges.
void publishGreeterPng(const std::filesystem::path& source,
                      const std::filesystem::path& directory, uid_t sourceOwner);
}
