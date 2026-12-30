#include "TileScheduler.hpp"

#include <algorithm>
#include <cmath>

namespace chalbi {

void TileScheduler::restart(uint32_t width, uint32_t height, CropRect c) {
    width_ = width; height_ = height; cursor_ = sample_ = 0;
    // Edges snap to the 8-pixel workgroup so a dispatch can't spill past the crop.
    auto lo = [](float f, uint32_t size) { return static_cast<uint32_t>(std::clamp(f, 0.f, 1.f) * size) / 8 * 8; };
    auto hi = [](float f, uint32_t size) {
        return std::min((static_cast<uint32_t>(std::ceil(std::clamp(f, 0.f, 1.f) * size)) + 7) / 8 * 8, size);
    };
    x0_ = lo(c.left, width); y0_ = lo(c.top, height); x1_ = hi(c.right, width); y1_ = hi(c.bottom, height);
    if (x1_ <= x0_ || y1_ <= y0_) { x0_ = y0_ = 0; x1_ = width; y1_ = height; }
    cols_ = (x1_ - x0_ + kTileSize - 1) / kTileSize;
    rows_ = (y1_ - y0_ + kTileSize - 1) / kTileSize;
}

std::vector<Tile> TileScheduler::next(uint32_t count) const {
    std::vector<Tile> out;
    const uint32_t end = std::min(cursor_ + count, tilesPerSweep());
    for (uint32_t i = cursor_; i < end; i++) {
        uint32_t x = x0_ + i % cols_ * kTileSize, y = y0_ + i / cols_ * kTileSize;
        out.push_back({x, y, std::min(kTileSize, x1_ - x), std::min(kTileSize, y1_ - y)});
    }
    return out;
}

void TileScheduler::finish(uint32_t count) {
    cursor_ += count;
    if (cursor_ >= tilesPerSweep()) { cursor_ = 0; sample_++; }
}

void FrameBudget::report(double ms, uint32_t traced) {
    if (!traced) return;
    lastMs_ = ms;
    const double per = ms / traced;
    msPerTile_ = msPerTile_ == 0 ? per : msPerTile_ + 0.25 * (per - msPerTile_);
    const double projected = msPerTile_ * tiles_;
    if (ms > 32) // far over: back off at once instead of waiting for the average
        tiles_ = static_cast<uint32_t>(std::max(1.0, std::floor(14.0 / per)));
    else if (projected > 16 && tiles_ > TileScheduler::kMinTiles) tiles_--;
    else if (projected < 12 && msPerTile_ * (tiles_ + 1) <= 16) tiles_++;
    tiles_ = std::clamp(tiles_, TileScheduler::kMinTiles, TileScheduler::kMaxTiles);
}

} // namespace chalbi
