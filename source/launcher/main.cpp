#include "picker.hpp"
#include "../ww1/sdl3/run.hpp"
#include "../ww2/sdl3/run.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <cstdio>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr char usage[] =
    "WarWind                                  Open the game picker\n"
    "WarWind --game ww1 [--data DIR] [options]\n"
    "WarWind --game ww2 [--enhanced] [--data DIR] [options]\n"
    "WarWind --verify-launcher DIR [1|2|3]    Test picker and optional game handoff\n"
    "Options following the title are passed to that game.\n";

int dispatch(int argc, char** argv) {
    using namespace std::literals;
    if (argc == 2 && (argv[1] == "--help"sv || argv[1] == "-h"sv)) {
        std::fputs(usage, stdout);
        return 0;
    }
    if (argc >= 3 && argv[1] == "--game"sv) {
        const bool first = argv[2] == "ww1"sv;
        if (first || argv[2] == "ww2"sv) {
            for (int i = 3; i < argc; ++i) {
                const std::string_view arg = argv[i];
                if (arg == "--data" || arg == "--screenshot") {
                    if (++i >= argc || !*argv[i]) {
                        std::fprintf(stderr, "%s requires a path.\n", argv[i-1]);
                        return 64;
                    }
                } else if (arg == "--game" || (first && arg == "--enhanced")) {
                    std::fputs("Select one game. Enhanced is available only for War Wind II.\n", stderr);
                    return 64;
                }
            }
            argv[2] = argv[0];
            return (first ? ww1::run : ww2::run)(argc - 2, argv + 2);
        }
    }
    std::filesystem::path verify;
    int test_key = 0;
    if ((argc == 3 || argc == 4) && argv[1] == "--verify-launcher"sv && *argv[2]) {
        verify = argv[2];
        if (argc == 4) {
            const std::string_view key{argv[3]};
            if (key.size() != 1 || key[0] < '1' || key[0] > '3') return 64;
            test_key = key[0] - '0';
        }
    // Finder can supply a process serial number when opening the bundle.
    } else if (argc > 1 && !(argc == 2 && std::string_view(argv[1]).starts_with("-psn_"))) {
        std::fputs(usage, stderr);
        return 64;
    }

    const auto choice = launcher::choose(argv[0], verify, test_key);
    if (!choice) return test_key ? 1 : 0;
    const bool first = choice->edition == launcher::Edition::first;
    std::vector<std::string> flags{"--data", choice->installation.string()};
    if (choice->edition == launcher::Edition::second_enhanced) flags.emplace_back("--enhanced");
    if (test_key) {
        if (static_cast<int>(choice->edition) != test_key - 1) return 1;
        if (first) flags.insert(flags.end(), {"--screenshot", (verify / "ww1.bmp").string()});
        else flags.insert(flags.end(), {"--smoke-frames", "32"});
    }
    std::vector<char*> args{argv[0]};
    for (auto& flag : flags) args.push_back(flag.data());
    args.push_back(nullptr);
    const auto run = first ? ww1::run : ww2::run;
    return run(static_cast<int>(args.size() - 1), args.data());
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return dispatch(argc, argv);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "WarWind: %s\n", e.what());
        if (argc == 1) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "War Wind", e.what(), nullptr);
        return 1;
    }
}
