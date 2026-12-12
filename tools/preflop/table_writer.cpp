#include "table_writer.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <sstream>

#include "core/strategy/hand_class.h"

namespace poker::preflop {

namespace {

std::string thousandths(int k) {
    if (k == 1000) return "1";
    std::string s = std::to_string(k);
    s = std::string(3 - std::min<std::size_t>(3, s.size()), '0') + s;
    while (!s.empty() && s.back() == '0') s.pop_back();
    return "0." + s;
}

std::string actionName(const TreeAction& a) {
    switch (a.kind) {
        case TreeAction::Kind::Fold: return "fold";
        case TreeAction::Kind::Check: return "check";
        case TreeAction::Kind::Call: return "call";
        case TreeAction::Kind::Raise: return "raise:" + sizeText(a.toBB) + "bb";
        case TreeAction::Kind::AllIn: return "allin";
    }
    return "?";
}

}  // namespace

std::vector<int> roundedThousandths(const std::vector<double>& frequencies) {
    std::vector<int> k(frequencies.size());
    for (std::size_t a = 0; a < frequencies.size(); ++a) k[a] = static_cast<int>(std::lround(frequencies[a] * 1000.0));
    const auto largest = static_cast<std::size_t>(std::max_element(frequencies.begin(), frequencies.end()) - frequencies.begin());
    const int total = std::accumulate(k.begin(), k.end(), 0);
    k[largest] += 1000 - total;
    return k;
}

std::string writeApproximateTable(const std::vector<SolvedDepth>& depths, const std::vector<std::string>& bucketLabels,
                                  const std::vector<std::string>& notes) {
    std::ostringstream out;
    out << "# APPROXIMATE: heads-up preflop strategy from tools/hu_preflop (M11). Not full solver output.\n";
    for (const std::string& n : notes) out << "# " << n << "\n";
    out << "\nformat poker-strategy 2\nname hu_preflop_approximate\nversion 1\nsource approximate\nbuckets";
    for (const std::string& b : bucketLabels) out << ' ' << b;
    out << "\n";
    const auto& names = allHandClasses();
    for (const SolvedDepth& d : depths) {
        const Tree& tree = d.solver->tree();
        out << "\n# --- " << sizeText(tree.stack) << " big blinds (bucket " << d.bucket << "), exploitability "
            << d.exploitabilityMbb << " mbb per hand ---\n";
        for (std::size_t n = 0; n < tree.nodes.size(); ++n) {
            const Node& node = tree.nodes[n];
            if (node.player < 0) continue;
            out << "spot 2 " << (node.player == 0 ? "BTN" : "BB") << ' ' << d.bucket << ' ' << node.history << "\n";
            const auto s = d.solver->strategy(static_cast<int>(n));
            for (std::size_t i = 0; i < static_cast<std::size_t>(kClasses); ++i) {
                std::vector<double> f(node.actions.size());
                for (std::size_t a = 0; a < f.size(); ++a) f[a] = s[a][i];
                const auto k = roundedThousandths(f);
                out << names[i];
                for (std::size_t a = 0; a < f.size(); ++a) {
                    if (k[a] > 0) out << ' ' << actionName(node.actions[a]) << ':' << thousandths(k[a]);
                }
                out << "\n";
            }
        }
    }
    return out.str();
}

}  // namespace poker::preflop
