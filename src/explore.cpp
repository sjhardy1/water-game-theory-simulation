// Parameter exploration for the three-party water-governance game.
//
// Reuses the model classes from simulation.cpp and adds two experiments:
//
//   1. boundaries: for each parameter, scan a range of values and use bisection
//      to find the exact values where the system's end state changes
//      (e.g. B = Cv, where villagers switch from limited to full participation).
//
//   2. optimize:   search for the parameter configuration that makes the system
//      converge fastest (to a chosen end state, by default (1,1,1)). A parameter
//      that keeps improving in the same direction (e.g. toward +infinity) is
//      stopped after --max-tries consecutive improving moves and flagged.
//
// Results are written as JSON + CSV for plotting in Python.
//
// Build:  g++ -std=c++17 -O2 -o water_explore src/explore.cpp
// Run:    ./water_explore                 (both experiments, Scenario 2)
//         ./water_explore --help

#define WATER_SIM_NO_MAIN
#include "simulation.cpp"

#include <limits>
#include <set>

static const std::vector<std::string> PARAM_NAMES = {"Rm", "Cm", "Dm", "B", "Rs",
                                                     "Cs", "Ds", "E", "Dv", "Cv"};
static const double INF = std::numeric_limits<double>::infinity();

// JSON has no infinity; write null instead.
static std::string jnum(double v) { return std::isfinite(v) ? num(v) : "null"; }

static std::string joinStrings(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) out += (i ? sep : "") + v[i];
    return out;
}

// ---------------------------------------------------------------------------
// ConvergenceAnalyzer
//
// Runs one simulation until it reaches its end state (or tMax) and reports:
//   end     : where each probability ends up: '1', '0', or 'm' (stays mixed,
//             e.g. z when B == Cv exactly)
//   settle  : time until each probability stays within `tol` of its end value
//             (the same definition the Python time plots use)
//
// The end state is predicted from the sign of each player's payoff advantage
// U_first - U_second (the bracket in the replicator equation): positive means
// that probability is heading to 1, negative to 0.
//
// Near a boundary convergence becomes very slow, so for classification a run
// may stop early (after `softLimit`), but only if the predicted corner is
// stable: at the corner itself, every player is still pushed toward it. If the
// prediction is not yet stable the run continues; if it hits tMax first, the
// prediction is walked corner-to-corner (flipping the player pushed hardest
// the other way) until it reaches a stable corner. If that walk loops without
// ever reaching one, the run never settles and the looping players are
// labelled 'c' (cycling), e.g. "(c,c,0)".
// ---------------------------------------------------------------------------
struct Outcome {
    std::array<char, 3> end{};
    std::array<double, 3> settleEach{};
    double settle = INF;      // time until all three have settled
    bool converged = false;   // reached its end state before tMax
    bool cycling = false;     // no stable corner: some players loop forever ('c')
    std::string label() const {
        return std::string("(") + end[0] + "," + end[1] + "," + end[2] + ")";
    }
};

class ConvergenceAnalyzer {
public:
    double tMax = 20.0;   // give up after this much simulated time
    double softLimit = INF;  // classification only: may stop after this once the prediction is stable
    double tol = 0.01;    // "settled" = within tol of the end value
    double eps = 1e-4;    // stop once every probability is this close to its end corner

    Outcome analyze(const ModelParameters& p, const GameState& start) const {
        EvolutionaryGame game(p);

        // Step size: small enough for RK4 to stay accurate when parameters get large.
        double scale = 0;
        for (const auto& [k, v] : p.toDictionary()) scale += std::fabs(v);
        const double h = std::min(1e-3, 0.1 / std::max(scale, 1e-9));
        const double advTol = 1e-9 * std::max(1.0, scale);

        auto predict = [&](const GameState& s) {
            auto U = game.calculateExpectedPayoffs(s);
            std::array<char, 3> e{};
            for (int i = 0; i < 3; ++i) {
                double adv = U[i][0] - U[i][1];
                e[i] = adv > advTol ? '1' : (adv < -advTol ? '0' : 'm');
            }
            return e;
        };
        // The corner named by `e` (mixed probabilities keep their current value).
        auto cornerOf = [](const std::array<char, 3>& e, const GameState& s) {
            const double c[3] = {s.x, s.y, s.z};
            double v[3];
            for (int i = 0; i < 3; ++i) v[i] = e[i] == '1' ? 1.0 : e[i] == '0' ? 0.0 : c[i];
            return GameState(s.t, v[0], v[1], v[2]);
        };
        auto isStable = [&](const std::array<char, 3>& e, const GameState& s) {
            return predict(cornerOf(e, s)) == e;
        };
        // One best-response step between corners: flip the player pushed hardest
        // away from corner `e`. Returns -1 in `flipped` if `e` is already stable.
        auto walkStep = [&](std::array<char, 3>& e, const GameState& s) {
            GameState c = cornerOf(e, s);
            auto U = game.calculateExpectedPayoffs(c);
            auto want = predict(c);
            int flip = -1;
            double biggest = -1;
            for (int i = 0; i < 3; ++i)
                if (want[i] != e[i] && std::fabs(U[i][0] - U[i][1]) > biggest) {
                    biggest = std::fabs(U[i][0] - U[i][1]);
                    flip = i;
                }
            if (flip >= 0) e[flip] = want[flip];
            return flip;
        };
        // Follow best responses between corners until reaching a stable one.
        auto walkToStable = [&](std::array<char, 3> e, const GameState& s) {
            for (int iter = 0; iter < 8 && walkStep(e, s) >= 0; ++iter) {}
            return e;
        };
        // Which players change at least once along that walk (used to name the
        // players caught in a loop when no stable corner is ever reached).
        auto cornerFlips = [&](std::array<char, 3> e, const GameState& s) {
            std::array<bool, 3> flipped{};
            for (int iter = 0; iter < 8; ++iter) {
                int f = walkStep(e, s);
                if (f < 0) break;
                flipped[f] = true;
            }
            return flipped;
        };

        std::vector<std::array<double, 4>> traj;   // (t, x, y, z)
        GameState s = start;
        s.t = 0;
        traj.push_back({0, s.x, s.y, s.z});

        Outcome out;
        while (s.t < tMax) {
            s = rk4(game, s, h);
            traj.push_back({s.t, s.x, s.y, s.z});

            auto e = predict(s);
            const double c[3] = {s.x, s.y, s.z};
            bool done = true;
            for (int i = 0; i < 3 && done; ++i)
                done = e[i] != 'm' && std::fabs(c[i] - (e[i] == '1' ? 1.0 : 0.0)) < eps;
            // Also require the corner itself to be stable: close to a tipping point a
            // player's push can flip sign within eps of the corner (e.g. x when y ~ eps).
            if (done && isStable(e, s)) { out.converged = true; break; }
            if (s.t >= softLimit && isStable(e, s)) break;   // classification is settled
        }

        out.end = predict(s);
        if (!out.converged && !isStable(out.end, s)) {
            // No stable corner predicted yet. Walk toward one; if the walk goes round
            // in a loop instead, the system never settles (e.g. government and
            // enterprises chasing each other). Mark the players caught in the
            // loop with 'c' (cycling).
            auto walked = walkToStable(out.end, s);
            if (isStable(walked, s)) {
                out.end = walked;
            } else {
                for (int i = 0; i < 3; ++i)
                    if (cornerFlips(out.end, s)[i]) out.end[i] = 'c';
                out.cycling = true;
            }
        }
        if (!out.converged) {
            // Ran out of time. Still counts as converged if the only unfinished
            // probabilities are ones that genuinely stay mixed (zero advantage).
            const double c[3] = {s.x, s.y, s.z};
            bool ok = true;
            for (int i = 0; i < 3; ++i)
                if (out.end[i] != 'm' && std::fabs(c[i] - (out.end[i] == '1' ? 1.0 : 0.0)) > tol)
                    ok = false;
            out.converged = ok;
        }

        // Settle time per probability: last moment it was farther than tol from its
        // end value, interpolated between steps.
        for (int i = 0; i < 3; ++i) {
            const double target = out.end[i] == '1' ? 1.0 : out.end[i] == '0' ? 0.0 : traj.back()[i + 1];
            double settle = 0;
            for (size_t k = traj.size() - 1; k-- > 0;) {
                double d0 = std::fabs(traj[k][i + 1] - target);
                if (d0 > tol) {
                    double d1 = std::fabs(traj[k + 1][i + 1] - target);
                    double f = (d0 - d1) > 0 ? (d0 - tol) / (d0 - d1) : 1.0;
                    settle = traj[k][0] + std::clamp(f, 0.0, 1.0) * (traj[k + 1][0] - traj[k][0]);
                    break;
                }
            }
            out.settleEach[i] = settle;
        }
        out.settle = out.converged
            ? *std::max_element(out.settleEach.begin(), out.settleEach.end())
            : INF;
        return out;
    }

private:
    static GameState rk4(const EvolutionaryGame& g, const GameState& s, double h) {
        auto add = [](const GameState& a, const std::array<double, 3>& d, double k) {
            return GameState(a.t + k, a.x + k * d[0], a.y + k * d[1], a.z + k * d[2]);
        };
        auto k1 = g.calculateDerivatives(s);
        auto k2 = g.calculateDerivatives(add(s, k1, h / 2));
        auto k3 = g.calculateDerivatives(add(s, k2, h / 2));
        auto k4 = g.calculateDerivatives(add(s, k3, h));
        GameState n(s.t + h,
                    s.x + h / 6 * (k1[0] + 2 * k2[0] + 2 * k3[0] + k4[0]),
                    s.y + h / 6 * (k1[1] + 2 * k2[1] + 2 * k3[1] + k4[1]),
                    s.z + h / 6 * (k1[2] + 2 * k2[2] + 2 * k3[2] + k4[2]));
        n.x = std::clamp(n.x, 0.0, 1.0);
        n.y = std::clamp(n.y, 0.0, 1.0);
        n.z = std::clamp(n.z, 0.0, 1.0);
        return n;
    }
};

// Runs every start and summarises: the set of end states reached (joined with
// "|" if different starts end differently) and the mean settle time.
struct MultiOutcome {
    std::string label;
    double meanSettle = INF;
    bool allConverged = true;
};

static MultiOutcome analyzeStarts(const ConvergenceAnalyzer& a, const ModelParameters& p,
                                  const std::vector<GameState>& starts) {
    std::set<std::string> labels;
    MultiOutcome m;
    double sum = 0;
    for (const auto& s : starts) {
        Outcome o = a.analyze(p, s);
        labels.insert(o.label());
        if (!o.converged) m.allConverged = false;
        sum += o.settle;
    }
    m.label = joinStrings(std::vector<std::string>(labels.begin(), labels.end()), "|");
    m.meanSettle = m.allConverged ? sum / starts.size() : INF;
    return m;
}

// ---------------------------------------------------------------------------
// BoundaryFinder
// ---------------------------------------------------------------------------
struct Boundary {
    std::string parameter;
    double value;
    std::string below, above;   // end state just below / just above the boundary
    double bracket;             // width of the final bisection interval
};

struct ScanPoint {
    std::string parameter;
    double value;
    std::string label;
};

class BoundaryFinder {
public:
    ConvergenceAnalyzer analyzer;
    ModelParameters base;
    std::vector<GameState> starts;
    int gridPoints = 61;
    double tolerance = 1e-4;   // stop bisecting when the interval is this narrow

    std::string endStateAt(const std::string& param, double v) const {
        ModelParameters p = base;
        p.setParameter(param, v);
        return analyzeStarts(analyzer, p, starts).label;
    }

    // Coarse scan of [lo, hi], then bisection inside every interval whose two
    // ends have different end states. (Two boundaries closer together than the
    // scan spacing can be missed; increase --grid if that's a concern.)
    void find(const std::string& param, double lo, double hi,
              std::vector<ScanPoint>& scan, std::vector<Boundary>& found) const {
        std::vector<double> vals;
        std::vector<std::string> labels;
        for (int i = 0; i < gridPoints; ++i) {
            double v = lo + (hi - lo) * i / (gridPoints - 1);
            vals.push_back(v);
            labels.push_back(endStateAt(param, v));
            scan.push_back({param, v, labels.back()});
        }

        std::vector<Boundary> local;
        for (int i = 0; i + 1 < gridPoints; ++i) {
            if (labels[i] == labels[i + 1]) continue;
            double a = vals[i], b = vals[i + 1];
            std::string la = labels[i], lb = labels[i + 1];
            while (b - a > tolerance) {
                double m = 0.5 * (a + b);
                std::string lm = endStateAt(param, m);
                if (lm == la) a = m;
                else { b = m; lb = lm; }
            }
            local.push_back({param, 0.5 * (a + b), la, lb, b - a});
        }

        // A value exactly on a boundary (e.g. B == Cv on the grid) has its own
        // "mixed" end state and shows up as two back-to-back boundaries; merge them.
        for (const auto& b : local) {
            if (!found.empty() && found.back().parameter == param &&
                std::fabs(found.back().value - b.value) < 10 * tolerance &&
                found.back().above == b.below) {
                found.back().above = b.above;
                found.back().value = 0.5 * (found.back().value + b.value);
            } else {
                found.push_back(b);
            }
        }
    }
};

// ---------------------------------------------------------------------------
// ConvergenceOptimizer
//
// Pattern (coordinate) search minimising the mean time until all three
// probabilities settle, averaged over the starting grid.
//   - Each sweep tries moving each parameter up and down by its step.
//   - After an improving move it keeps going the same way with doubling steps.
//   - A parameter that has improved --max-tries times in a row in the same
//     direction is frozen and reported as "still improving toward +/-infinity".
//   - When a sweep improves nothing, all steps are halved; the search stops when
//     steps are tiny, every parameter is frozen, or --max-evals is used up.
// ---------------------------------------------------------------------------
struct Evaluation {
    int id;
    std::string moved;      // parameter changed for this trial ("" for the start)
    ModelParameters params;
    double objective;       // mean settle time, INF if infeasible
    std::string status;     // ok / constraint / not-converged / wrong-end-state
    std::string endState;
    bool accepted;
};

struct ParamSummary {
    std::string name;
    double start, best;
    std::string outcome;
};

class ConvergenceOptimizer {
public:
    ConvergenceAnalyzer analyzer;
    std::vector<GameState> starts;
    std::vector<std::string> vary = PARAM_NAMES;
    std::string target = "(1,1,1)";   // required end state, or "any"
    bool paperConstraints = true;
    int maxEvals = 400;
    int maxTries = 8;
    double minRelImprove = 1e-3;      // smaller improvements don't count
    double minStep = 0.01;

    std::vector<Evaluation> history;
    std::vector<ParamSummary> summary;
    ModelParameters best;
    double bestObjective = INF;
    std::string stopReason;

    // Paper's assumptions: parameters non-negative (except Cm), and each
    // costly action is worth more than it costs: Rm > Cm, Rs > Cs, B > Cv.
    bool violatesConstraints(const ModelParameters& p) const {
        if (!paperConstraints) return false;
        for (const auto& n : PARAM_NAMES)
            if (n != "Cm" && p.getParameter(n) < 0) return true;
        return !(p.Rm > p.Cm && p.Rs > p.Cs && p.B > p.Cv);
    }

    Evaluation evaluate(const ModelParameters& p, const std::string& moved) {
        Evaluation e{static_cast<int>(history.size()), moved, p, INF, "ok", "", false};
        if (violatesConstraints(p)) {
            e.status = "constraint";
        } else {
            MultiOutcome m = analyzeStarts(analyzer, p, starts);
            e.endState = m.label;
            if (!m.allConverged) e.status = "not-converged";
            else if (target != "any" && m.label != target) e.status = "wrong-end-state";
            else e.objective = m.meanSettle;
        }
        history.push_back(e);
        return e;
    }

    void run(const ModelParameters& start) {
        history.clear();
        summary.clear();
        const size_t n = vary.size();
        std::vector<double> step(n), startVal(n);
        std::vector<int> streak(n, 0), lastDir(n, 0), trend(n, 0);
        std::vector<bool> frozen(n, false), changedObjective(n, false);

        ModelParameters x = start;
        Evaluation e0 = evaluate(x, "");
        if (!std::isfinite(e0.objective))
            throw std::runtime_error("Starting configuration is infeasible (" + e0.status +
                                     ", end state " + e0.endState +
                                     "). Pick another --scenario, --set or --target.");
        history.back().accepted = true;
        double f = e0.objective;

        for (size_t i = 0; i < n; ++i) {
            startVal[i] = x.getParameter(vary[i]);
            step[i] = std::max(0.1 * std::fabs(startVal[i]), 1.0);
        }

        auto better = [&](double r) { return r < f * (1 - minRelImprove); };
        auto budgetLeft = [&]() { return static_cast<int>(history.size()) < maxEvals; };

        stopReason = "evaluation budget used up";
        while (budgetLeft()) {
            bool improvedAny = false;
            for (size_t i = 0; i < n && budgetLeft(); ++i) {
                if (frozen[i]) continue;
                int moveDir = 0;
                for (int dir : {+1, -1}) {
                    if (!budgetLeft()) break;
                    ModelParameters c = x;
                    c.setParameter(vary[i], x.getParameter(vary[i]) + dir * step[i]);
                    Evaluation e = evaluate(c, vary[i]);
                    // Relative test: parameters with no real effect (E, Dv) still nudge
                    // the step size, which moves the time by a rounding-level amount.
                    if (std::isfinite(e.objective) && std::fabs(e.objective - f) > 1e-6 * f)
                        changedObjective[i] = true;
                    if (better(e.objective)) {
                        x = c; f = e.objective; history.back().accepted = true;
                        moveDir = dir;
                        break;
                    }
                }
                if (moveDir == 0) { streak[i] = 0; lastDir[i] = 0; continue; }

                improvedAny = true;
                streak[i] = (lastDir[i] == moveDir) ? streak[i] + 1 : 1;
                lastDir[i] = moveDir;

                // Keep going the same way with doubling steps while it helps.
                double s = step[i];
                while (streak[i] < maxTries && budgetLeft()) {
                    s *= 2;
                    ModelParameters c = x;
                    c.setParameter(vary[i], x.getParameter(vary[i]) + moveDir * s);
                    Evaluation e = evaluate(c, vary[i]);
                    if (!better(e.objective)) break;
                    x = c; f = e.objective; history.back().accepted = true;
                    ++streak[i];
                }
                if (streak[i] >= maxTries) { frozen[i] = true; trend[i] = moveDir; }
            }

            if (std::all_of(frozen.begin(), frozen.end(), [](bool b) { return b; })) {
                stopReason = "every parameter was frozen";
                break;
            }
            if (!improvedAny) {
                bool allSmall = true;
                for (size_t i = 0; i < n; ++i)
                    if (!frozen[i]) { step[i] *= 0.5; if (step[i] >= minStep) allSmall = false; }
                if (allSmall) { stopReason = "converged (steps below --min-step)"; break; }
            }
        }

        best = x;
        bestObjective = f;
        for (size_t i = 0; i < n; ++i) {
            std::string outcome;
            if (frozen[i])
                outcome = std::string("still improving toward ") + (trend[i] > 0 ? "+" : "-") +
                          "infinity; stopped after " + std::to_string(maxTries) + " tries";
            else if (!changedObjective[i])
                outcome = "no effect on convergence time";
            else
                outcome = "settled at a local optimum (or limited by a constraint)";
            summary.push_back({vary[i], startVal[i], x.getParameter(vary[i]), outcome});
        }
    }
};

// ---------------------------------------------------------------------------
// Export
// ---------------------------------------------------------------------------
static void writeBoundaries(const fs::path& dir, const std::string& name, int scenario,
                            const BoundaryFinder& bf,
                            const std::vector<std::pair<std::string, std::pair<double, double>>>& ranges,
                            const std::vector<ScanPoint>& scan, const std::vector<Boundary>& found) {
    fs::create_directories(dir);
    std::ofstream js(dir / (name + ".json"));
    js << "{\n  \"experiment\": \"boundaries\",\n"
       << "  \"description\": \"Parameter values where the end state changes (one parameter varied at a time)\",\n"
       << "  \"scenario\": " << scenario << ",\n"
       << "  \"baseParameters\": " << bf.base.toJSON() << ",\n"
       << "  \"starts\": " << bf.starts.size() << ",\n"
       << "  \"tMax\": " << num(bf.analyzer.tMax) << ",\n"
       << "  \"bisectionTolerance\": " << num(bf.tolerance) << ",\n"
       << "  \"parameters\": [\n";
    for (size_t r = 0; r < ranges.size(); ++r) {
        const auto& [p, range] = ranges[r];
        js << "    {\"parameter\": \"" << p << "\", \"baseValue\": " << num(bf.base.getParameter(p))
           << ", \"range\": [" << num(range.first) << ", " << num(range.second) << "],\n"
           << "     \"boundaries\": [";
        bool first = true;
        for (const auto& b : found) {
            if (b.parameter != p) continue;
            js << (first ? "" : ", ") << "{\"value\": " << num(b.value) << ", \"below\": \"" << b.below
               << "\", \"above\": \"" << b.above << "\", \"bracket\": " << num(b.bracket) << "}";
            first = false;
        }
        js << "],\n     \"scan\": [";
        first = true;
        for (const auto& s : scan) {
            if (s.parameter != p) continue;
            js << (first ? "" : ", ") << "{\"value\": " << num(s.value) << ", \"endState\": \"" << s.label << "\"}";
            first = false;
        }
        js << "]}" << (r + 1 < ranges.size() ? ",\n" : "\n");
    }
    js << "  ]\n}\n";

    std::ofstream cs(dir / (name + ".csv"));
    cs << "parameter,value,below,above,bracket\n";
    for (const auto& b : found)
        cs << b.parameter << "," << num(b.value) << ",\"" << b.below << "\",\"" << b.above << "\","
           << num(b.bracket) << "\n";

    std::ofstream ss(dir / (name + "_scan.csv"));
    ss << "parameter,value,endState\n";
    for (const auto& s : scan) ss << s.parameter << "," << num(s.value) << ",\"" << s.label << "\"\n";
}

// 2-D map: end state over a grid of two parameters (everything else at base).
static void writeMap(const fs::path& dir, int scenario, const BoundaryFinder& bf,
                     const std::string& px, std::pair<double, double> rx,
                     const std::string& py, std::pair<double, double> ry, int n) {
    fs::create_directories(dir);
    const std::string name = "map_" + px + "_" + py;
    std::map<std::string, int> counts;
    std::ostringstream rows;
    for (int j = 0; j < n; ++j) {
        const double vy = ry.first + (ry.second - ry.first) * j / (n - 1);
        for (int i = 0; i < n; ++i) {
            const double vx = rx.first + (rx.second - rx.first) * i / (n - 1);
            ModelParameters p = bf.base;
            p.setParameter(px, vx);
            p.setParameter(py, vy);
            const std::string label = analyzeStarts(bf.analyzer, p, bf.starts).label;
            ++counts[label];
            rows << num(vx) << "," << num(vy) << ",\"" << label << "\"\n";
        }
    }
    std::ofstream cs(dir / (name + ".csv"));
    cs << px << "," << py << ",endState\n" << rows.str();

    std::ofstream js(dir / (name + ".json"));
    js << "{\n  \"experiment\": \"map\",\n  \"scenario\": " << scenario
       << ",\n  \"baseParameters\": " << bf.base.toJSON()
       << ",\n  \"x\": {\"parameter\": \"" << px << "\", \"range\": [" << num(rx.first) << ", " << num(rx.second) << "]}"
       << ",\n  \"y\": {\"parameter\": \"" << py << "\", \"range\": [" << num(ry.first) << ", " << num(ry.second) << "]}"
       << ",\n  \"grid\": " << n << ",\n  \"starts\": " << bf.starts.size()
       << ",\n  \"cellsPerEndState\": {";
    bool first = true;
    for (const auto& [label, c] : counts) {
        js << (first ? "" : ", ") << "\"" << label << "\": " << c;
        first = false;
    }
    js << "},\n  \"cellsFile\": \"" << name << ".csv\"\n}\n";

    std::cout << "Map " << px << " x " << py << " (Scenario " << scenario << ", " << n << "x" << n << "):\n";
    for (const auto& [label, c] : counts)
        std::cout << "  " << std::left << std::setw(26) << label << std::right << c << " cells\n";
    std::cout << "  -> " << (dir / (name + ".csv")).string() << ", " << name << ".json\n";
}

static void writeOptimization(const fs::path& dir, const std::string& name, int scenario,
                              const ConvergenceOptimizer& opt) {
    fs::create_directories(dir);
    const Evaluation& first = opt.history.front();
    std::ofstream js(dir / (name + ".json"));
    js << "{\n  \"experiment\": \"optimize\",\n"
       << "  \"description\": \"Parameter configuration with the shortest mean time to convergence\",\n"
       << "  \"scenario\": " << scenario << ",\n"
       << "  \"target\": \"" << opt.target << "\",\n"
       << "  \"paperConstraints\": " << (opt.paperConstraints ? "true" : "false") << ",\n"
       << "  \"starts\": " << opt.starts.size() << ",\n"
       << "  \"settleTolerance\": " << num(opt.analyzer.tol) << ",\n"
       << "  \"maxTries\": " << opt.maxTries << ",\n"
       << "  \"maxEvals\": " << opt.maxEvals << ",\n"
       << "  \"evaluations\": " << opt.history.size() << ",\n"
       << "  \"stopReason\": \"" << opt.stopReason << "\",\n"
       << "  \"startParameters\": " << first.params.toJSON() << ",\n"
       << "  \"startSettleTime\": " << jnum(first.objective) << ",\n"
       << "  \"bestParameters\": " << opt.best.toJSON() << ",\n"
       << "  \"bestSettleTime\": " << jnum(opt.bestObjective) << ",\n"
       << "  \"parameterSummary\": [\n";
    for (size_t i = 0; i < opt.summary.size(); ++i) {
        const auto& s = opt.summary[i];
        js << "    {\"parameter\": \"" << s.name << "\", \"start\": " << num(s.start)
           << ", \"best\": " << num(s.best) << ", \"outcome\": \"" << s.outcome << "\"}"
           << (i + 1 < opt.summary.size() ? ",\n" : "\n");
    }
    js << "  ],\n  \"history\": [\n";
    for (size_t i = 0; i < opt.history.size(); ++i) {
        const auto& e = opt.history[i];
        js << "    {\"eval\": " << e.id << ", \"moved\": \"" << e.moved << "\", \"objective\": "
           << jnum(e.objective) << ", \"status\": \"" << e.status << "\", \"endState\": \""
           << e.endState << "\", \"accepted\": " << (e.accepted ? "true" : "false")
           << ", \"parameters\": " << e.params.toJSON() << "}"
           << (i + 1 < opt.history.size() ? ",\n" : "\n");
    }
    js << "  ]\n}\n";

    // One row per evaluation; empty objective = infeasible.
    std::ofstream cs(dir / (name + ".csv"));
    cs << "eval,moved,accepted,objective,status,endState";
    for (const auto& p : PARAM_NAMES) cs << "," << p;
    cs << "\n";
    for (const auto& e : opt.history) {
        cs << e.id << "," << e.moved << "," << (e.accepted ? 1 : 0) << ","
           << (std::isfinite(e.objective) ? num(e.objective) : "") << "," << e.status << ",\""
           << e.endState << "\"";
        for (const auto& p : PARAM_NAMES) cs << "," << num(e.params.getParameter(p));
        cs << "\n";
    }
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------
static void printExploreHelp() {
    std::cout <<
R"(Usage: water_explore [boundaries|optimize|map|all] [options]

End states are written like (x,y,z): 1 / 0 = that player ends fully on its
first / second strategy, m = stays mixed, c = cycles forever (never settles).
"A|B" means different starting states end in different places.

Common options:
  --scenario 1|2      base parameter set                          (default: 2)
  --set P=V           override a base parameter (repeatable)
  --out DIR           output directory                            (default: output)
  --starts N          starting states per configuration; evenly spaced grid
                      as in water_sim (27 = 3x3x3)                (default: 27)
  --tmax T            longest simulated time per run (optimize)   (default: 20)
  --tol X             "settled" = stays within X of end value     (default: 0.01)

boundaries (writes boundaries.json, boundaries.csv, boundaries_scan.csv):
  --params a,b,...    parameters to examine                       (default: all 10)
  --range P=lo:hi     scan range for P (repeatable)  (default: 0:300, Cm -300:300)
  --grid N            coarse scan points per parameter            (default: 61)
  --btol X            bisection stops at this interval width      (default: 1e-4)
  --btmax T           near a boundary runs barely move; after this time a run
                      stops as soon as the direction every player is pushed in
                      points at a stable corner (hard limit 20x)  (default: 5)

map (writes map_P_Q.csv / .json; end state on a 2-D grid of two parameters):
  --map-x P=lo:hi     parameter and range on the horizontal axis  (required)
  --map-y Q=lo:hi     parameter and range on the vertical axis    (required)
  --map-grid N        cells per side                              (default: 41)
  (uses --btmax like boundaries)

optimize (writes optimization.json, optimization.csv):
  --vary a,b,...      parameters the optimizer may change         (default: all 10)
  --target S          required end state, e.g. 1,1,1, or "any"    (default: 1,1,1)
  --max-evals N       total configurations to try                 (default: 400)
  --max-tries N       consecutive improving moves in one direction
                      before a parameter is frozen as unbounded   (default: 8)
  --no-paper-constraints  allow negative values and Rm<=Cm, Rs<=Cs, B<=Cv
)";
}

static std::vector<std::string> splitNames(const std::string& s) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) if (!item.empty()) out.push_back(item);
    return out;
}

int main(int argc, char** argv) {
    std::string mode = "all";
    int scenario = 2;
    fs::path outDir = "output";
    int nStarts = 27;
    ConvergenceAnalyzer analyzer;
    std::vector<std::pair<std::string, double>> overrides;
    std::vector<std::string> params = PARAM_NAMES, vary = PARAM_NAMES;
    std::map<std::string, std::pair<double, double>> customRanges;
    int grid = 61, maxEvals = 400, maxTries = 8;
    double btol = 1e-4, btmax = 5.0;
    std::string mapX, mapY;
    std::pair<double, double> mapXR, mapYR;
    int mapGrid = 41;
    std::string target = "(1,1,1)";
    bool paperConstraints = true;

    try {
        int i = 1;
        if (argc > 1 && argv[1][0] != '-') mode = argv[i++];
        if (mode != "all" && mode != "boundaries" && mode != "optimize" && mode != "map")
            throw std::invalid_argument("Unknown mode: " + mode);
        for (; i < argc; ++i) {
            std::string a = argv[i];
            auto next = [&]() -> std::string {
                if (i + 1 >= argc) throw std::invalid_argument("Missing value after " + a);
                return argv[++i];
            };
            if (a == "--help" || a == "-h") { printExploreHelp(); return 0; }
            else if (a == "--scenario") scenario = std::stoi(next());
            else if (a == "--out") outDir = next();
            else if (a == "--starts") nStarts = std::stoi(next());
            else if (a == "--tmax") analyzer.tMax = std::stod(next());
            else if (a == "--tol") analyzer.tol = std::stod(next());
            else if (a == "--params") params = splitNames(next());
            else if (a == "--vary") vary = splitNames(next());
            else if (a == "--grid") grid = std::max(2, std::stoi(next()));
            else if (a == "--btol") btol = std::stod(next());
            else if (a == "--btmax") btmax = std::stod(next());
            else if (a == "--max-evals") maxEvals = std::stoi(next());
            else if (a == "--max-tries") maxTries = std::max(1, std::stoi(next()));
            else if (a == "--no-paper-constraints") paperConstraints = false;
            else if (a == "--target") {
                std::string t = next();
                target = (t == "any") ? "any" : "(" + t + ")";
            }
            else if (a == "--map-grid") mapGrid = std::max(2, std::stoi(next()));
            else if (a == "--set" || a == "--range" || a == "--map-x" || a == "--map-y") {
                std::string kv = next();
                auto eq = kv.find('=');
                if (eq == std::string::npos) throw std::invalid_argument(a + " expects P=...");
                std::string key = kv.substr(0, eq), val = kv.substr(eq + 1);
                if (a == "--set") overrides.emplace_back(key, std::stod(val));
                else {
                    auto colon = val.find(':');
                    if (colon == std::string::npos) throw std::invalid_argument(a + " expects P=lo:hi");
                    std::pair<double, double> r{std::stod(val.substr(0, colon)), std::stod(val.substr(colon + 1))};
                    if (a == "--range") customRanges[key] = r;
                    else if (a == "--map-x") { mapX = key; mapXR = r; }
                    else { mapY = key; mapYR = r; }
                }
            }
            else throw std::invalid_argument("Unknown option: " + a);
        }

        ModelParameters base = scenario == 1 ? ModelParameters::localScenario1()
                                             : ModelParameters::localScenario2();
        for (const auto& [k, v] : overrides) base.setParameter(k, v);
        for (const auto& p : params) base.getParameter(p);   // validates names
        for (const auto& p : vary) base.getParameter(p);
        const auto starts = Simulation::initialStates(nStarts, 5110);

        if (mode == "all" || mode == "boundaries") {
            BoundaryFinder bf;
            bf.analyzer = analyzer;
            bf.analyzer.softLimit = btmax;
            bf.analyzer.tMax = 20 * btmax;
            bf.base = base;
            bf.starts = starts;
            bf.gridPoints = grid;
            bf.tolerance = btol;

            std::vector<std::pair<std::string, std::pair<double, double>>> ranges;
            std::vector<ScanPoint> scan;
            std::vector<Boundary> found;
            std::cout << "Boundaries (Scenario " << scenario << ", base end state "
                      << analyzeStarts(bf.analyzer, base, starts).label << "):\n";
            for (const auto& p : params) {
                auto range = customRanges.count(p) ? customRanges[p]
                           : (p == "Cm" ? std::make_pair(-300.0, 300.0) : std::make_pair(0.0, 300.0));
                ranges.emplace_back(p, range);
                size_t before = found.size();
                bf.find(p, range.first, range.second, scan, found);
                if (found.size() == before)
                    std::cout << "  " << p << ": no change in end state over ["
                              << num(range.first) << ", " << num(range.second) << "]\n";
                for (size_t k = before; k < found.size(); ++k)
                    std::cout << "  " << p << " = " << std::fixed << std::setprecision(4)
                              << found[k].value << std::defaultfloat << ":  " << found[k].below
                              << " below  ->  " << found[k].above << " above\n";
            }
            writeBoundaries(outDir, "boundaries", scenario, bf, ranges, scan, found);
            std::cout << "  -> " << (outDir / "boundaries.json").string() << ", boundaries.csv, boundaries_scan.csv\n\n";
        }

        if (mode == "map") {
            if (mapX.empty() || mapY.empty())
                throw std::invalid_argument("map needs --map-x P=lo:hi and --map-y Q=lo:hi");
            base.getParameter(mapX);
            base.getParameter(mapY);
            BoundaryFinder bf;
            bf.analyzer = analyzer;
            bf.analyzer.softLimit = btmax;
            bf.analyzer.tMax = 20 * btmax;
            bf.base = base;
            bf.starts = starts;
            writeMap(outDir, scenario, bf, mapX, mapXR, mapY, mapYR, mapGrid);
        }

        if (mode == "all" || mode == "optimize") {
            ConvergenceOptimizer opt;
            opt.analyzer = analyzer;
            opt.starts = starts;
            opt.vary = vary;
            opt.target = target;
            opt.paperConstraints = paperConstraints;
            opt.maxEvals = maxEvals;
            opt.maxTries = maxTries;
            opt.run(base);

            const double t0 = opt.history.front().objective;
            std::cout << "Optimization (Scenario " << scenario << ", target " << target << "): "
                      << opt.history.size() << " evaluations, " << opt.stopReason << "\n"
                      << "  mean settle time: " << num(t0) << " -> " << num(opt.bestObjective)
                      << "  (" << std::fixed << std::setprecision(1)
                      << 100.0 * (1 - opt.bestObjective / t0) << "% faster)\n" << std::defaultfloat;
            for (const auto& s : opt.summary)
                std::cout << "  " << std::left << std::setw(3) << s.name << std::right << " "
                          << std::setw(10) << num(s.start) << " -> " << std::setw(10) << num(s.best)
                          << "   " << s.outcome << "\n";
            writeOptimization(outDir, "optimization", scenario, opt);
            std::cout << "  -> " << (outDir / "optimization.json").string() << ", optimization.csv\n";
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
