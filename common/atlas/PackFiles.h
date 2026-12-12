#pragma once
// Reads files from Bedrock resource packs as the game ships them: loose files, or
// bundled into "__brarchive/<dir>.brarchive" archives (16-byte header, then
// 256-byte entries: u8 name length, name, u32 offset, u32 size; then the data).

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace atlas {

class Brarchive {
public:
    // Throws FormatError on a malformed archive.
    explicit Brarchive(std::vector<std::uint8_t> data);
    static std::optional<Brarchive> open(std::filesystem::path const& file);

    [[nodiscard]] std::optional<std::span<std::uint8_t const>> find(std::string_view name) const;
    [[nodiscard]] std::size_t size() const { return mEntries.size(); }

private:
    std::vector<std::uint8_t>                                         mData;
    std::unordered_map<std::string, std::pair<std::size_t, std::size_t>> mEntries; // name -> (offset, size)
};

// Searches pack roots in priority order (first added wins).
class PackFiles {
public:
    void addRoot(std::filesystem::path root) { mRoots.push_back(std::move(root)); }
    // The game's built-in packs under <game>/data/resource_packs: newest "vanilla_x.y.z" first, then "vanilla".
    void addGameVanilla(std::filesystem::path const& resourcePacksDir);
    [[nodiscard]] std::size_t rootCount() const { return mRoots.size(); }

    // `path` relative to a pack root, without extension when `exts` is given
    // (e.g. "textures/blocks/grass_top" with {".png", ".tga"}).
    std::optional<std::vector<std::uint8_t>> read(std::string const& path, std::initializer_list<char const*> exts = {""});

private:
    Brarchive const* archive(std::filesystem::path const& file);

    std::vector<std::filesystem::path>                                   mRoots;
    std::map<std::filesystem::path, std::unique_ptr<Brarchive>>          mArchives; // null = missing
};

} // namespace atlas
