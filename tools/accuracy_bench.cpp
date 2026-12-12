// Accuracy benchmark (docs/accuracy_plan.md, part 6): runs the app's advice on every spot of a
// benchmark file and reports agreement with the reference answers, by category.
//
// Usage: accuracy_bench <data dir> [spot file, default benchmark/spots_v1.txt]
//                       [--write-baseline <file>] [--list-disagreements]
//
// The report is Markdown on standard output. --write-baseline writes the per-category counts
// that tests/app/test_benchmark.cpp checks against (a change may raise them, never lower them).

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

#include "app/logic/advice_runner.h"
#include "app/logic/benchmark.h"

using namespace poker;
using namespace poker::app;

namespace {

std::string percent1(int part, int whole) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f%%", whole == 0 ? 0.0 : 100.0 * part / whole);
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: accuracy_bench <data dir> [spot file] [--write-baseline <file>] [--list-disagreements]\n");
        return 2;
    }
    const std::string dataDir = argv[1];
    std::string spotFile = "benchmark/spots_v1.txt";
    std::string baselinePath;
    bool listAll = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--write-baseline" && i + 1 < argc) baselinePath = argv[++i];
        else if (a == "--list-disagreements") listAll = true;
        else spotFile = a;
    }
    const auto read = [&](const std::string& path) -> std::optional<std::string> {
        std::ifstream in(dataDir + "/" + path, std::ios::binary);
        if (!in) return std::nullopt;
        std::ostringstream s;
        s << in.rdbuf();
        return s.str();
    };
    try {
        const auto data = loadAdviceData(read);
        for (const std::string& e : data->errors) std::fprintf(stderr, "data: %s\n", e.c_str());
        const auto text = read(spotFile);
        if (!text) throw std::runtime_error(spotFile + ": cannot open the file");
        const BenchmarkSet set = parseBenchmark(*text, spotFile, read);
        const BenchmarkResult r = runBenchmark(set, *data, data->review.value_or(ReviewSettings{}));

        std::printf("## Accuracy benchmark: %s\n\n", spotFile.c_str());
        std::printf("**Agreement over comparable spots: %d of %d (%s)**; %d spots not comparable, excluded (listed as their own rows). %d spots run in %.1f s.\n\n",
                    r.agreedTotal, r.spotsTotal, percent1(r.agreedTotal, r.spotsTotal).c_str(), r.excludedTotal,
                    r.spotsTotal + r.excludedTotal, r.seconds);
        std::printf("Agreement: the advised action's group (fold, check or call, bet or raise) is one the reference accepts. Top: it is the reference's main answer. Not comparable: the app's answer is outside the reference's game (a limp against a push/fold chart).\n\n");
        std::printf("| Category | Source | Comparable spots | Agreement | Top agreement | Not comparable |\n|---|---|---|---|---|---|\n");
        for (const CategoryResult& c : r.categories) {
            if (c.notComparable) {
                std::printf("| %s | %s | | n/a | n/a | %d |\n", c.category.c_str(), c.source.c_str(), c.spots);
                continue;
            }
            std::printf("| %s | %s | %d | %d (%s) | %d (%s) | %d |\n", c.category.c_str(), c.source.c_str(), c.spots, c.agreed,
                        percent1(c.agreed, c.spots).c_str(), c.topAgreed, percent1(c.topAgreed, c.spots).c_str(), c.excluded);
        }
        std::printf("| **All** | | %d | %d (%s) | %d (%s) | %d |\n\n", r.spotsTotal, r.agreedTotal,
                    percent1(r.agreedTotal, r.spotsTotal).c_str(), r.topAgreedTotal, percent1(r.topAgreedTotal, r.spotsTotal).c_str(),
                    r.excludedTotal);

        if (!r.groups.empty()) {
            std::printf("By group:\n\n| Category / group | Comparable spots | Agreement | Not comparable |\n|---|---|---|---|\n");
            for (const CategoryResult& g : r.groups) {
                std::printf("| %s | %d | %d (%s) | %d |\n", g.category.c_str(), g.spots, g.agreed, percent1(g.agreed, g.spots).c_str(), g.excluded);
            }
            std::printf("\n");
        }

        // Disagreements by category and what the app did instead.
        std::map<std::string, std::map<std::string, int>> instead;
        for (const SpotResult& s : r.spots) {
            if (s.agreed || !s.comparable) continue;
            std::string expected;
            for (const auto& [g, f] : s.spot->answer) expected += (expected.empty() ? "" : "/") + std::string(groupName(g));
            ++instead[s.spot->category]["reference " + expected + ", app " + (s.ours ? std::string(groupName(*s.ours)) : "no advice")];
        }
        std::printf("Disagreements by kind:\n\n| Category | Kind | Spots |\n|---|---|---|\n");
        for (const auto& [cat, kinds] : instead) {
            for (const auto& [kind, n] : kinds) std::printf("| %s | %s | %d |\n", cat.c_str(), kind.c_str(), n);
        }
        if (instead.empty()) std::printf("| none | | |\n");
        if (listAll) {
            std::printf("\nEvery disagreement:\n\n");
            for (const SpotResult& s : r.spots) {
                if (!s.agreed && s.comparable) std::printf("- %s (%s): app %s; %s\n", s.spot->id.c_str(), s.spot->category.c_str(), s.ourText.c_str(), s.spot->note.c_str());
            }
            std::printf("\nNot comparable:\n\n");
            for (const SpotResult& s : r.spots) {
                if (!s.comparable) std::printf("- %s (%s): app %s; %s\n", s.spot->id.c_str(), s.spot->category.c_str(), s.ourText.c_str(), s.spot->note.c_str());
            }
        }
        std::printf("\nSources:\n\n");
        for (const auto& [id, description] : set.sources) std::printf("- **%s**: %s\n", id.c_str(), description.c_str());

        if (!baselinePath.empty()) {
            std::ofstream out(baselinePath, std::ios::binary);
            out << "# Accuracy benchmark baseline: per category: comparable spots, spots in agreement, in top agreement,\n"
                << "# and spots not comparable (excluded), as measured by\n"
                << "# tools/accuracy_bench on " << spotFile << ". tests/app/test_benchmark.cpp fails if agreement drops below these.\n"
                << "format poker-benchmark-baseline 1\n";
            for (const CategoryResult& c : r.categories) out << "category " << c.category << " " << c.spots << " " << c.agreed << " " << c.topAgreed << " " << c.excluded << "\n";
            const BenchmarkResult quick = runQuickBenchmark(set, *data, data->review.value_or(ReviewSettings{}));
            out << "# The quick subset the tests run (small categories in full, every " << kQuickStride << "th spot of larger ones):\n";
            for (const CategoryResult& c : quick.categories) out << "quick " << c.category << " " << c.spots << " " << c.agreed << " " << c.topAgreed << " " << c.excluded << "\n";
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
