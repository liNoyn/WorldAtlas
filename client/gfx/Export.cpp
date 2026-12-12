#include "gfx/Export.h"

#include "atlas/Strings.h"

#include <algorithm>
#include <climits>
#include <cstdio>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image_write.h>

namespace atlas::client {

MapExport::~MapExport() {
    if (mThread.joinable()) mThread.join();
}

std::string MapExport::takeResult() {
    std::lock_guard lock(mMutex);
    return std::exchange(mResult, {});
}

bool MapExport::start(RegionStore* store, int dim, std::filesystem::path file, ShadeSettings shade) {
    if (mRunning || !store) return false;
    if (mThread.joinable()) mThread.join();
    mRunning  = true;
    mProgress = 0;
    mThread   = std::thread([this, store, dim, file = std::move(file), shade] {
        std::string result;
        try {
            auto refs = store->index(dim);
            if (refs.empty()) throw std::runtime_error(tr(Str::ExportEmpty));
            int x0 = INT_MAX, z0 = INT_MAX, x1 = INT_MIN, z1 = INT_MIN;
            for (auto const& r : refs) {
                x0 = std::min(x0, r.x);
                z0 = std::min(z0, r.z);
                x1 = std::max(x1, r.x);
                z1 = std::max(z1, r.z);
            }
            long long const wBlocks = static_cast<long long>(x1 - x0 + 1) * 256, hBlocks = static_cast<long long>(z1 - z0 + 1) * 256;
            int             f       = 1; // blocks per pixel
            while (wBlocks / f > 8192 || hBlocks / f > 8192) f *= 2;
            int const w = static_cast<int>(wBlocks / f), h = static_cast<int>(hBlocks / f), per = 256 / std::min(f, 256);
            std::vector<std::uint32_t> img(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0xFF000000u);
            std::vector<std::uint32_t> px;
            std::size_t                done = 0;
            for (auto const& r : refs) {
                if (TileCache::shade(*store, {dim, r.x, r.z}, shade, px)) {
                    int const ox = (r.x - x0) * per, oz = (r.z - z0) * per;
                    int const step = 256 / per;
                    for (int y = 0; y < per; ++y)
                        for (int x = 0; x < per; ++x) {
                            auto p = px[static_cast<std::size_t>((y * step) * 256 + x * step)];
                            if (p >> 24) img[static_cast<std::size_t>(oz + y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(ox + x)] = p;
                        }
                }
                mProgress = static_cast<float>(++done) / static_cast<float>(refs.size());
            }
            std::error_code ec;
            std::filesystem::create_directories(file.parent_path(), ec);
            if (!stbi_write_png(file.string().c_str(), w, h, 4, img.data(), w * 4)) throw std::runtime_error(tr(Str::ExportWrite));
            char line[320];
            if (f > 1) std::snprintf(line, sizeof(line), tr(Str::ExportedScaled), file.filename().string().c_str(), w, h, f);
            else std::snprintf(line, sizeof(line), tr(Str::Exported), file.filename().string().c_str(), w, h);
            result = line;
        } catch (std::exception const& e) {
            char line[320];
            std::snprintf(line, sizeof(line), tr(Str::ExportFailed), e.what());
            result = line;
        }
        {
            std::lock_guard lock(mMutex);
            mResult = std::move(result);
        }
        mRunning = false;
    });
    return true;
}

} // namespace atlas::client
