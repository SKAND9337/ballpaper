#pragma once
#include "model.h"
namespace ballpaper {
Json makeLookPack();
void validateLookPack(const Json& pack);
// Import only presentation preferences. Returns the automatic backup directory.
fs::path importLookPack(const Json& pack);
}
