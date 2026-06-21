// Dubshaker - Standalone video stabilizer
// GPLv2 (derived from Deshaker by Gunnar Thalin)

#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

#include "pipeline.h"

static void print_usage(const char* prog) {
    fprintf(stderr,
        "Usage: %s <input.mp4> <output.mp4> [options]\n"
        "\n"
        "Options:\n"
        "  --pass1-only        Run motion analysis only (write log)\n"
        "  --pass2-only <log>  Run stabilization from existing log\n"
        "  --smoothness <n>    Path smoothing strength (1-100, default 50)\n"
        "  --zoom <pct>        Fixed zoom percent to hide borders (default 5)\n"
        "\n", prog);
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        print_usage(argv[0]);
        return 1;
    }

    const char* input_path = argv[1];
    const char* output_path = argv[2];

    StabilizerConfig config{};
    config.smoothness = 50;
    config.fixed_zoom_pct = 5.0;
    config.pass_mode = PassMode::Both;

    for (int i = 3; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--pass1-only") {
            config.pass_mode = PassMode::Pass1Only;
        } else if (arg == "--pass2-only" && i + 1 < argc) {
            config.pass_mode = PassMode::Pass2Only;
            config.log_path = argv[++i];
        } else if (arg == "--smoothness" && i + 1 < argc) {
            config.smoothness = atoi(argv[++i]);
        } else if (arg == "--zoom" && i + 1 < argc) {
            config.fixed_zoom_pct = atof(argv[++i]);
        } else {
            fprintf(stderr, "Unknown option: %s\n", arg.c_str());
            print_usage(argv[0]);
            return 1;
        }
    }

    return run_pipeline(input_path, output_path, config);
}
