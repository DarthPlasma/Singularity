// Translation of the core's messages. The texts are written in Italian; the
// application may install a table (Italian -> other language) at start.
#pragma once

#include <string>
#include <unordered_map>

namespace sing {

void setTranslations(std::unordered_map<std::string, std::string> table);

// The text in the chosen language (the Italian one when not in the table).
std::string loc(const std::string& italian);

}  // namespace sing
