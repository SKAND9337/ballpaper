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
// Orders: manual (keeps input order), name, name-desc, newest, oldest, largest, smallest, random.
// Random is stable within one process, so rescans keep their order until the app restarts.
void sortItems(std::vector<Item>& items, const std::string& order);
// The Library's saved sort, shared with the --layer picker. manual when unset or unreadable.
std::string librarySortOrder();
// Clears every Library filter but keeps the sort, which narrows nothing.
Json clearedLibraryFilters(const Json& filters);
// Pure matching is also used by smart buckets and unit tests.
bool matchesLibraryFilter(const Item& item, const Json& filter);
}
