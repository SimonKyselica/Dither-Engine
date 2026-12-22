#include "engine/asset_id.h"

#include <deque>
#include <unordered_map>

namespace engine {
namespace {

struct NameTable {
    // A deque never moves its contents, so the map can safely point into it.
    std::deque<std::string> names{""};
    std::unordered_map<std::string_view, AssetId> ids;
};

NameTable& Names() {
    static NameTable table;
    return table;
}

} // namespace

AssetId Asset(std::string_view name) {
    if (name.empty()) {
        return AssetId::None;
    }
    NameTable& table = Names();
    if (const auto found = table.ids.find(name); found != table.ids.end()) {
        return found->second;
    }
    const auto id = static_cast<AssetId>(table.names.size());
    table.names.emplace_back(name);
    table.ids.emplace(table.names.back(), id);
    return id;
}

const std::string& AssetName(AssetId id) {
    const NameTable& table = Names();
    const auto index = static_cast<std::size_t>(id);
    return index < table.names.size() ? table.names[index] : table.names[0];
}

std::size_t AssetIdLimit() {
    return Names().names.size();
}

} // namespace engine
