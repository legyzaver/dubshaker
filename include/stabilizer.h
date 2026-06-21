#pragma once

#include <vector>
#include <string>

struct GlobalMotion {
    double dx, dy, rotation, zoom;
};

struct FrameMotionLog {
    std::vector<GlobalMotion> motions;
    int width, height;
    double fps;

    bool save(const std::string& path) const;
    bool load(const std::string& path);
};

// Pass 1: estimate inter-frame motion using block matching + RANSAC affine fit
// (Ported from Deshaker's CalcGlobalMotion2 / RunProcPass1)
GlobalMotion estimate_motion(const uint8_t* prev_gray, const uint8_t* curr_gray,
                             int width, int height, int block_size = 16);

// Pass 2: smooth the cumulative motion path
// (Ported from Deshaker's MakePathMinimizeCurvature / MakePathGaussianFilter)
std::vector<GlobalMotion> smooth_path(const std::vector<GlobalMotion>& raw_motions,
                                       int smoothness);

// Compute the correction transform for a single frame
GlobalMotion compute_correction(const GlobalMotion& cumulative_raw,
                                const GlobalMotion& cumulative_smooth);
