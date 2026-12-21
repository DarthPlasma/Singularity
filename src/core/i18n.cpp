#include "core/i18n.h"

namespace sing {
namespace {
std::unordered_map<std::string, std::string>& table() {
    static std::unordered_map<std::string, std::string> t;
    return t;
}
}  // namespace

void setTranslations(std::unordered_map<std::string, std::string> t) { table() = std::move(t); }

std::string loc(const std::string& italian) {
    auto it = table().find(italian);
    return it != table().end() ? it->second : italian;
}

}  // namespace sing
