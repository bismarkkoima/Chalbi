#pragma once
#include <cstdint>
#include <vector>

namespace chalbi {

struct Tile { uint32_t x, y, w, h; };
struct CropRect { float left = 0, top = 0, right = 1, bottom = 1; }; // normalized

// Walks 64x64 tiles over the image, row by row. sampleIndex moves on only after a full sweep.
class TileScheduler {
public:
    static constexpr uint32_t kTileSize = 64, kMinTiles = 1, kMaxTiles = 16;

    // Starts again from sample 0. Pixels outside the crop are never scheduled, so they keep their value.
    void restart(uint32_t width, uint32_t height, CropRect crop = {});
    // Up to `count` tiles, never crossing the end of a sweep. Call finish() once they have been traced.
    std::vector<Tile> next(uint32_t count) const;
    void finish(uint32_t count);

    uint32_t sampleIndex() const { return sample_; }
    bool atSweepStart() const { return cursor_ == 0; }
    uint32_t tilesPerSweep() const { return cols_ * rows_; }
    uint32_t width() const { return width_; }
    uint32_t height() const { return height_; }

private:
    uint32_t width_ = 0, height_ = 0, x0_ = 0, y0_ = 0, x1_ = 0, y1_ = 0;
    uint32_t cols_ = 0, rows_ = 0, cursor_ = 0, sample_ = 0;
};

// Steers the tiles traced per frame toward a 12-16 ms GPU window.
class FrameBudget {
public:
    uint32_t tiles() const { return tiles_; }
    double lastMs() const { return lastMs_; }
    void report(double ms, uint32_t tilesTraced);

private:
    uint32_t tiles_ = 2;
    double lastMs_ = 0, msPerTile_ = 0;
};

} // namespace chalbi
