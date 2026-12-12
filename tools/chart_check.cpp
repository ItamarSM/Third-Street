// Checks preflop chart files (docs/charts.md): prints every error with its line, or a summary.
// Usage: chart_check <file.chart> [more files]. Exit code 1 if any file has errors.

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/strategy/chart.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: chart_check <file.chart> [more files]\n");
        return 2;
    }
    int bad = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string path = argv[i];
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            std::printf("%s: cannot open the file\n", path.c_str());
            ++bad;
            continue;
        }
        std::ostringstream text;
        text << in.rdbuf();
        const std::filesystem::path folder = std::filesystem::path(path).parent_path();
        const poker::ChartLoad load = poker::parseChart(text.str(), [&](const std::string& file) -> std::optional<std::string> {
            std::ifstream range(folder / file, std::ios::binary);
            if (!range) return std::nullopt;
            std::ostringstream content;
            content << range.rdbuf();
            return content.str();
        });
        if (!load.errors.empty()) {
            std::printf("%s", poker::formatChartErrors(path, load.errors).c_str());
            std::printf("%s: refused (%zu errors)\n", path.c_str(), load.errors.size());
            ++bad;
            continue;
        }
        const poker::Chart& c = *load.chart;
        std::printf("%s: OK: \"%s\" (%s), %d players, %g bb, %zu situations\n", path.c_str(), c.source.c_str(),
                    c.solver ? "kind solver" : "imported", c.players, c.stackBB, c.situations.size());
    }
    return bad > 0 ? 1 : 0;
}
