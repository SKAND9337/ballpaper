#pragma once
#include <filesystem>
#include <sys/types.h>
#include <unistd.h>
namespace ballpaper {
// The executable supplies a fixed destination. Parameterized here only so the
// filesystem and malformed-input behavior can be tested without privileges.
void publishGreeterPng(const std::filesystem::path& source,
                      const std::filesystem::path& directory, uid_t sourceOwner,
                      uid_t parentOwner = geteuid());
void setupGreeterDirectory(const std::filesystem::path& base, uid_t user);
}
