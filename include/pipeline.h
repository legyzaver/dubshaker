#pragma once

#include <string>

enum class PassMode { Both, Pass1Only, Pass2Only };

struct StabilizerConfig {
    int smoothness = 50;
    double fixed_zoom_pct = 5.0;
    PassMode pass_mode = PassMode::Both;
    std::string log_path;
};

int run_pipeline(const char* input_path, const char* output_path,
                 const StabilizerConfig& config);
