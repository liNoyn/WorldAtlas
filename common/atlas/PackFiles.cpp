#include "atlas/PackFiles.h"

#include "atlas/Bytes.h"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace atlas {

namespace fs = std::filesystem;

namespace {
constexpr std::uint8_t kMagic[8] = {0x7d, 0x27, 0x25, 0xb1, 0xa0, 0x52, 0x70, 0x26};
constexpr std::size_t  kEntry    = 256;

std::optional<std::vector<std::uint8_t>> readAll(fs::path const& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), {});
}

// "1.26.40" -> comparable tuple
std::vector<int> versionOf(std::string_view s) {
    std::vector<int> v;
    int              cur = 0;
    bool             any = false;
    for (char c : s) {
        if (c >= '0' && c <= '9') {
            cur = cur * 10 + (c - '0');
            any = true;
        } else if (c == '.') {
            v.push_back(cur);
            cur = 0;
        } else {
            return {};
        }
    }
    if (any) v.push_back(cur);
    return v;
}
} // namespace

Brarchive::Brarchive(std::vector<std::uint8_t> data) : mData(std::move(data)) {
    if (mData.size() < 16 || !std::equal(std::begin(kMagic), std::end(kMagic), mData.begin())) throw FormatError("not a brarchive");
    ByteReader r(mData);
    r.skip(8);
    auto count = r.u32();
    r.skip(4); // version
    if (count > 1'000'000 || 16 + static_cast<std::size_t>(count) * kEntry > mData.size()) throw FormatError("bad brarchive count");
    std::size_t const base = 16 + static_cast<std::size_t>(count) * kEntry;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::size_t e   = 16 + i * kEntry;
        std::size_t len = mData[e];
        if (len > kEntry - 9) throw FormatError("bad brarchive name");
        std::string name(reinterpret_cast<char const*>(&mData[e + 1]), len);
        ByteReader  er(std::span<std::uint8_t const>(mData).subspan(e + kEntry - 8, 8));
        std::size_t off = er.u32(), sz = er.u32();
        if (base + off + sz > mData.size()) throw FormatError("brarchive entry out of range");
        mEntries.emplace(std::move(name), std::make_pair(base + off, sz));
    }
}

std::optional<Brarchive> Brarchive::open(fs::path const& file) {
    auto data = readAll(file);
    if (!data) return std::nullopt;
    try {
        return Brarchive(std::move(*data));
    } catch (FormatError const&) {
        return std::nullopt;
    }
}

std::optional<std::span<std::uint8_t const>> Brarchive::find(std::string_view name) const {
    auto it = mEntries.find(std::string(name));
    if (it == mEntries.end()) return std::nullopt;
    return std::span<std::uint8_t const>(mData).subspan(it->second.first, it->second.second);
}

void PackFiles::addGameVanilla(fs::path const& dir) {
    std::error_code                              ec;
    std::vector<std::pair<std::vector<int>, fs::path>> versioned;
    for (auto const& e : fs::directory_iterator(dir, ec)) {
        auto name = e.path().filename().string();
        if (!e.is_directory() || !name.starts_with("vanilla_")) continue;
        auto v = versionOf(std::string_view(name).substr(8));
        if (!v.empty()) versioned.emplace_back(std::move(v), e.path());
    }
    std::sort(versioned.begin(), versioned.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
    for (auto& [v, p] : versioned) addRoot(p);
    addRoot(dir / "vanilla");
}

Brarchive const* PackFiles::archive(fs::path const& file) {
    auto it = mArchives.find(file);
    if (it == mArchives.end()) {
        std::unique_ptr<Brarchive> a;
        if (auto opened = Brarchive::open(file)) a = std::make_unique<Brarchive>(std::move(*opened));
        it = mArchives.emplace(file, std::move(a)).first;
    }
    return it->second.get();
}

std::optional<std::vector<std::uint8_t>> PackFiles::read(std::string const& path, std::initializer_list<char const*> exts) {
    auto        slash = path.rfind('/');
    std::string dir   = slash == std::string::npos ? std::string() : path.substr(0, slash);
    std::string base  = slash == std::string::npos ? path : path.substr(slash + 1);
    for (auto const& root : mRoots) {
        for (char const* ext : exts) {
            std::error_code ec;
            auto            loose = root / (path + ext);
            if (fs::is_regular_file(loose, ec)) {
                if (auto d = readAll(loose)) return d;
            }
            if (dir.empty()) continue;
            if (auto const* a = archive(root / "__brarchive" / (dir + ".brarchive"))) {
                if (auto s = a->find(base + ext)) return std::vector<std::uint8_t>(s->begin(), s->end());
            }
        }
    }
    return std::nullopt;
}

} // namespace atlas
