#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace ballpaper {
// Keywords from the XMP fields photo tools share (dc:subject, lr:hierarchicalSubject); never writes anything.
std::vector<std::string> xmpPacketKeywords(const std::string& packet);
std::string embeddedXmpPacket(const std::filesystem::path& image);
std::vector<std::string> sidecarXmpKeywords(const std::filesystem::path& image);
}
