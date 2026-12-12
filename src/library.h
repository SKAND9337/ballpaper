#pragma once
#include "model.h"
#include <functional>
namespace ballpaper {
// User annotations are preferences; media facts are disposable cached data.
Json loadLibraryAnnotations();
Json editLibraryAnnotation(const fs::path& path, const Json& changes);
Json libraryAnnotation(const Json& annotations, const fs::path& path);
void validateLibraryFilter(const Json& filter);
Json mediaFacts(const fs::path& path, bool colour = false, const std::atomic_bool* alive = nullptr);
std::vector<Item> filterLibrary(std::vector<Item> items, const Json& filter,
                              const std::atomic_bool* alive = nullptr);
// Pure matching is also used by smart buckets and unit tests.
bool matchesLibraryFilter(const Item& item, const Json& filter);
}
