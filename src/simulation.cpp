// Three-party evolutionary game: local government / enterprises / villagers.
// Replicates Ning (2025), "Evolutionary Game Theory and Simulation Analysis of
// Collaborative Governance of Rural Water Environment".
//
// Follows ClDiagram.png. This program only does the mathematics and exports the
// results as JSON + CSV; graphing (Visualizer, ReplayController) happens in Python.
//
// Build:  g++ -std=c++17 -O2 -o water_sim src/simulation.cpp
// Run:    ./water_sim                      (runs the paper's Fig. 1-5 experiments)
//         ./water_sim --help               (all options, custom sweeps)

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <random>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// Formats a number for JSON/CSV with enough precision for plotting.
static std::string num(double v) {
    std::ostringstream os;
    os << std::setprecision(10) << v;
    return os.str();
}

// ---------------------------------------------------------------------------
// ModelParameters
// ---------------------------------------------------------------------------
class ModelParameters {
public:
    // Government
    double Rm = 0, Cm = 0, Dm = 0, B = 0;
    // Enterprises
    double Rs = 0, Cs = 0, Ds = 0;
    // Villagers
    double E = 0, Dv = 0, Cv = 0;

    // Scenario 1 from the paper (Cm > 0, converges to (0,1,1)).
    static ModelParameters localScenario1() {
        ModelParameters p;
        p.Rm = 80; p.Cm = 40; p.Dm = 70; p.B = 50;
        p.Rs = 100; p.Cs = 60; p.Ds = 80;
        p.E = 30; p.Dv = 50; p.Cv = 20;
        return p;
    }

    // Scenario 2 from the paper: Scenario 1 with Cm = -20 (converges to (1,1,1)).
    static ModelParameters localScenario2() {
        ModelParameters p = localScenario1();
        p.Cm = -20;
        return p;
    }

    void setParameter(const std::string& name, double value) {
        *field(name) = value;
    }

    double getParameter(const std::string& name) const {
        return *const_cast<ModelParameters*>(this)->field(name);
    }

    std::map<std::string, double> toDictionary() const {
        return {{"Rm", Rm}, {"Cm", Cm}, {"Dm", Dm}, {"B", B},
                {"Rs", Rs}, {"Cs", Cs}, {"Ds", Ds},
                {"E", E},   {"Dv", Dv}, {"Cv", Cv}};
    }

    std::string toJSON() const {
        std::ostringstream os;
        os << "{";
        bool first = true;
        for (const auto& [k, v] : toDictionary()) {
            os << (first ? "" : ", ") << "\"" << k << "\": " << num(v);
            first = false;
        }
        os << "}";
        return os.str();
    }

private:
    double* field(const std::string& name) {
        if (name == "Rm") return &Rm;
        if (name == "Cm") return &Cm;
        if (name == "Dm") return &Dm;
        if (name == "B")  return &B;
        if (name == "Rs") return &Rs;
        if (name == "Cs") return &Cs;
        if (name == "Ds") return &Ds;
        if (name == "E")  return &E;
        if (name == "Dv") return &Dv;
        if (name == "Cv") return &Cv;
        throw std::invalid_argument("Unknown parameter: " + name);
    }
};

struct FloodEvent {
    double start = 0;
    double duration = 0;
    double intensity = 1;
};

struct FloodDeltas {
    double Cm = 10;
    double Dm = 60;
    double Cs = 110;
    double Cv = 40;
    double recoveryB = 20;

    void set(const std::string& name, double value) {
        if (name == "Cm") Cm = value;
        else if (name == "Dm") Dm = value;
        else if (name == "Cs") Cs = value;
        else if (name == "Cv") Cv = value;
        else if (name == "B") recoveryB = value;
        else throw std::invalid_argument(
            "Flood delta must be one of Cm, Dm, Cs, Cv, or B: " + name);
    }

    std::string toJSON() const {
        return "{\"Cm\": " + num(Cm) + ", \"Dm\": " + num(Dm) +
               ", \"Cs\": " + num(Cs) + ", \"Cv\": " + num(Cv) +
               ", \"recoveryB\": " + num(recoveryB) + "}";
    }
};

struct FloodConfiguration {
    FloodEvent event;
    FloodDeltas deltas;
    double recoveryDuration = 0.1;

    std::string toJSON() const {
        const double eventEnd = event.start + event.duration;
        return "{\"type\": \"flood\", \"start\": " + num(event.start) +
               ", \"duration\": " + num(event.duration) +
               ", \"eventEnd\": " + num(eventEnd) +
               ", \"intensity\": " + num(event.intensity) +
               ", \"recoveryDuration\": " + num(recoveryDuration) +
               ", \"recoveryEnd\": " + num(eventEnd + recoveryDuration) +
               ", \"deltas\": " + deltas.toJSON() + "}";
    }
};

// ---------------------------------------------------------------------------
// GameState
// ---------------------------------------------------------------------------
class GameState {
public:
    double t = 0;
    double x = 0;  // P(government chooses strict supervision)
    double y = 0;  // P(enterprise chooses compliant discharge)
    double z = 0;  // P(villagers choose full participation)

    GameState() = default;
    GameState(double t_, double x_, double y_, double z_) : t(t_), x(x_), y(y_), z(z_) {}

    std::array<double, 3> toVector() const { return {x, y, z}; }

    std::map<std::string, double> toDictionary() const {
        return {{"t", t}, {"x", x}, {"y", y}, {"z", z}};
    }

    std::string toJSON() const {
        return "{\"t\": " + num(t) + ", \"x\": " + num(x) +
               ", \"y\": " + num(y) + ", \"z\": " + num(z) + "}";
    }
};

// ---------------------------------------------------------------------------
// PayOffMatrix  (Table 1 of the paper)
//
// Index convention for getPayoff(x, y, z): 1 = first strategy, 0 = second.
//   x: 1 = strict supervision,   0 = non-strict supervision
//   y: 1 = compliant discharge,  0 = extensive profit-seeking (pollute)
//   z: 1 = full participation,   0 = limited participation
// Returned triple is (government, enterprise, villagers).
// ---------------------------------------------------------------------------
class PayOffMatrix {
public:
    explicit PayOffMatrix(const ModelParameters& p) : parameters(p) { buildMatrix(); }

    void buildMatrix() {
        const ModelParameters& p = parameters;
        // Full participation (z = 1)
        matrix[1][1][1] = {p.Rm - p.Cm - p.B, p.Rs - p.Cs, p.E + p.B - p.Cv};
        matrix[1][0][1] = {p.Rm - p.Cm - p.B, -p.Ds,       p.B - p.Cv - p.Dv};
        matrix[0][1][1] = {p.Rm - p.B,        p.Rs - p.Cs, p.E + p.B - p.Cv};
        matrix[0][0][1] = {-p.B - p.Dm,       -p.Ds,       p.B - p.Cv - p.Dv};
        // Limited participation (z = 0)
        matrix[1][1][0] = {p.Rm - p.Cm,       p.Rs - p.Cs, p.E};
        matrix[1][0][0] = {p.Rm - p.Cm,       -p.Ds,       -p.Dv};
        matrix[0][1][0] = {p.Rm,              p.Rs - p.Cs, p.E};
        matrix[0][0][0] = {-p.Dm,             0.0,         -p.Dv};
    }

    std::array<double, 3> getPayoff(int x, int y, int z) const {
        return matrix[x][y][z];
    }

private:
    ModelParameters parameters;
    std::array<std::array<std::array<std::array<double, 3>, 2>, 2>, 2> matrix{};
};

// ---------------------------------------------------------------------------
// EvolutionaryGame
//
// Everything is computed generically from the payoff matrix (not from the
// paper's simplified closed forms), so changes to PayOffMatrix flow through.
// ---------------------------------------------------------------------------
class EvolutionaryGame {
public:
    explicit EvolutionaryGame(const ModelParameters& p) : parameters(p), matrix(p) {}

    const ModelParameters& getParameters() const { return parameters; }

    // Returns [player][strategy]: player 0 = gov, 1 = enterprise, 2 = villagers;
    // strategy 0 = first strategy (strict / compliant / full),
    // strategy 1 = second strategy (non-strict / pollute / limited).
    // (The paper's U_x, U_{1-x}, U_y, U_{1-y}, U_z, U_{1-z}.)
    std::array<std::array<double, 2>, 3> calculateExpectedPayoffs(const GameState& s) const {
        const double px[2] = {1 - s.x, s.x};  // probability of index 0 / index 1
        const double py[2] = {1 - s.y, s.y};
        const double pz[2] = {1 - s.z, s.z};

        std::array<std::array<double, 2>, 3> U{};
        for (int own = 1; own >= 0; --own) {
            const int k = 1 - own;  // 0 for first strategy, 1 for second
            for (int a = 0; a < 2; ++a)
                for (int b = 0; b < 2; ++b) {
                    // Government fixes x = own, averages over enterprise (a) and villagers (b)
                    U[0][k] += py[a] * pz[b] * matrix.getPayoff(own, a, b)[0];
                    // Enterprise fixes y = own, averages over government (a) and villagers (b)
                    U[1][k] += px[a] * pz[b] * matrix.getPayoff(a, own, b)[1];
                    // Villagers fix z = own, averages over government (a) and enterprise (b)
                    U[2][k] += px[a] * py[b] * matrix.getPayoff(a, b, own)[2];
                }
        }
        return U;
    }

    // Population-average payoffs (the paper's U-bar_x, U-bar_y, U-bar_z).
    std::array<double, 3> calculateAveragePayoffs(const GameState& s) const {
        auto U = calculateExpectedPayoffs(s);
        const double p[3] = {s.x, s.y, s.z};
        std::array<double, 3> avg{};
        for (int i = 0; i < 3; ++i) avg[i] = p[i] * U[i][0] + (1 - p[i]) * U[i][1];
        return avg;
    }

    // Replicator dynamics: F(p) = p (U_p - U-bar) = p(1-p)(U_p - U_{1-p}).
    // Equivalent to the paper's Eqs. (1)-(3):
    //   F(x) = x(1-x)[(1-y)(Rm+Dm) - Cm]
    //   F(y) = y(1-y)[Rs - Cs + (x+z-xz)Ds]
    //   F(z) = z(1-z)(B - Cv)
    std::array<double, 3> calculateDerivatives(const GameState& s) const {
        auto U = calculateExpectedPayoffs(s);
        auto avg = calculateAveragePayoffs(s);
        const double p[3] = {s.x, s.y, s.z};
        return {p[0] * (U[0][0] - avg[0]),
                p[1] * (U[1][0] - avg[1]),
                p[2] * (U[2][0] - avg[2])};
    }

private:
    ModelParameters parameters;
    PayOffMatrix matrix;
};

// ---------------------------------------------------------------------------
// SimulationResult
// ---------------------------------------------------------------------------
class SimulationResult {
public:
    ModelParameters parameters;
    std::vector<GameState> history;
    GameState finalState;

    std::string toJSON() const {
        std::ostringstream os;
        os << "{\"parameters\": " << parameters.toJSON()
           << ", \"initialState\": " << (history.empty() ? GameState{} : history.front()).toJSON()
           << ", \"finalState\": " << finalState.toJSON()
           << ", \"history\": [";
        for (size_t i = 0; i < history.size(); ++i)
            os << (i ? ", " : "") << history[i].toJSON();
        os << "]}";
        return os.str();
    }

    // One row per recorded time step, with a header line.
    std::string toCSV() const {
        std::ostringstream os;
        os << "t,x,y,z\n";
        for (const auto& s : history)
            os << num(s.t) << "," << num(s.x) << "," << num(s.y) << "," << num(s.z) << "\n";
        return os.str();
    }
};

// ---------------------------------------------------------------------------
// Simulation
//
// Integrates the replicator equations with classic 4th-order Runge-Kutta
// (fixed step), recording `samples` evenly spaced states over [0, duration].
// ---------------------------------------------------------------------------
class Simulation {
public:
    double duration;
    GameState initialState;
    int samples;        // number of recorded states (incl. t = 0 and t = duration)
    double maxStep;     // largest internal RK4 step

    Simulation(const EvolutionaryGame& g, double duration_, GameState init,
               int samples_ = 50, double maxStep_ = 1e-4,
               std::optional<FloodConfiguration> flood_ = std::nullopt)
        : duration(duration_), initialState(init), samples(std::max(2, samples_)),
          maxStep(maxStep_), game(g), flood(std::move(flood_)) {}

    SimulationResult run() const { return runFrom(initialState); }

    // `count` runs from initial states spread evenly over [0,1]^3 (as in the paper's
    // Figs. 1-2, which use 125 = 5^3 runs). The largest k with k^3 <= count gives a
    // k x k x k grid at cell centres (i + 0.5) / k, e.g. 0.1, 0.3, ..., 0.9 for k = 5;
    // this keeps starts off the cube's faces, where a strategy can never change.
    // Any runs beyond k^3 start from uniformly random states.
    std::vector<SimulationResult> runMultiple(int count, unsigned seed = 5110) const {
        std::vector<SimulationResult> results;
        for (const auto& s : initialStates(count, seed)) results.push_back(runFrom(s));
        return results;
    }

    ModelParameters parametersAt(double t) const {
        ModelParameters p = game.getParameters();
        if (!flood || flood->event.intensity == 0 || t < flood->event.start) return p;

        const double eventEnd = flood->event.start + flood->event.duration;
        const double recoveryEnd = eventEnd + flood->recoveryDuration;
        double shockScale = 1.0;
        double recoveryProgress = 0.0;

        if (t > eventEnd && t < recoveryEnd) {
            recoveryProgress = (t - eventEnd) / flood->recoveryDuration;
            shockScale = 1.0 - recoveryProgress;
        } else if (t >= recoveryEnd) {
            shockScale = 0.0;
            recoveryProgress = 1.0;
        }

        const double intensity = flood->event.intensity;
        p.Cm += flood->deltas.Cm * intensity * shockScale;
        p.Dm += flood->deltas.Dm * intensity;
        p.Cs += flood->deltas.Cs * intensity * shockScale;
        p.Cv += flood->deltas.Cv * intensity * shockScale;
        p.B += flood->deltas.recoveryB * intensity * recoveryProgress;
        return p;
    }

    static std::vector<GameState> initialStates(int count, unsigned seed) {
        int k = 0;
        while ((k + 1) * (k + 1) * (k + 1) <= count) ++k;

        std::vector<GameState> states;
        for (int i = 0; i < k; ++i)
            for (int j = 0; j < k; ++j)
                for (int l = 0; l < k; ++l)
                    states.emplace_back(0, (i + 0.5) / k, (j + 0.5) / k, (l + 0.5) / k);

        std::mt19937 rng(seed);
        std::uniform_real_distribution<double> U(0.0, 1.0);
        while (static_cast<int>(states.size()) < count) {
            double x = U(rng), y = U(rng), z = U(rng);
            states.emplace_back(0, x, y, z);
        }
        return states;
    }

private:
    EvolutionaryGame game;
    std::optional<FloodConfiguration> flood;

    double nextBoundaryAfter(double t) const {
        if (!flood || flood->event.intensity == 0) return duration;

        const double eventEnd = flood->event.start + flood->event.duration;
        const double recoveryEnd = eventEnd + flood->recoveryDuration;
        for (double boundary : {flood->event.start, eventEnd, recoveryEnd})
            if (boundary > t && boundary < duration) return boundary;
        return duration;
    }

    bool endsAtEventStart(double t) const {
        return flood && flood->event.intensity > 0 &&
            std::fabs(t - flood->event.start) <=
            1e-12 * std::max(1.0, std::fabs(t));
    }

    std::array<double, 3> derivativesAt(const GameState& s) const {
        if (!flood || flood->event.intensity == 0) return game.calculateDerivatives(s);
        return EvolutionaryGame(parametersAt(s.t)).calculateDerivatives(s);
    }

    GameState step(const GameState& s, double h, bool endBeforeEventStart) const {
        auto add = [](const GameState& a, const std::array<double, 3>& d, double k) {
            return GameState(a.t + k, a.x + k * d[0], a.y + k * d[1], a.z + k * d[2]);
        };
        auto k1 = derivativesAt(s);
        auto k2 = derivativesAt(add(s, k1, h / 2));
        auto k3 = derivativesAt(add(s, k2, h / 2));
        GameState k4State = add(s, k3, h);
        if (endBeforeEventStart) k4State.t = std::nextafter(k4State.t, s.t);
        auto k4 = derivativesAt(k4State);
        GameState n = s;
        n.t += h;
        n.x += h / 6 * (k1[0] + 2 * k2[0] + 2 * k3[0] + k4[0]);
        n.y += h / 6 * (k1[1] + 2 * k2[1] + 2 * k3[1] + k4[1]);
        n.z += h / 6 * (k1[2] + 2 * k2[2] + 2 * k3[2] + k4[2]);
        // Exact dynamics stay in [0,1]^3; clamp only guards against round-off.
        n.x = std::clamp(n.x, 0.0, 1.0);
        n.y = std::clamp(n.y, 0.0, 1.0);
        n.z = std::clamp(n.z, 0.0, 1.0);
        return n;
    }

    SimulationResult runFrom(const GameState& init) const {
        SimulationResult r;
        r.parameters = game.getParameters();
        GameState s = init;
        s.t = 0;
        r.history.push_back(s);

        const double interval = duration / (samples - 1);
        for (int i = 1; i < samples; ++i) {
            const double target = i * interval;
            if (!flood || flood->event.intensity == 0) {
                const int substeps = std::max(1, static_cast<int>(std::ceil(interval / maxStep)));
                const double h = interval / substeps;
                for (int k = 0; k < substeps; ++k) s = step(s, h, false);
            } else {
                while (s.t < target) {
                    double h = std::min(maxStep, target - s.t);
                    const double boundary = nextBoundaryAfter(s.t);
                    if (boundary < s.t + h) h = boundary - s.t;
                    const bool eventStartBoundary = endsAtEventStart(s.t + h);
                    s = step(s, h, eventStartBoundary);
                    if (std::fabs(s.t - boundary) <= 1e-12 * std::max(1.0, std::fabs(boundary)))
                        s.t = boundary;
                }
            }
            s.t = target;  // avoid accumulated floating-point drift in t
            r.history.push_back(s);
        }
        r.finalState = s;
        return r;
    }
};

// ---------------------------------------------------------------------------
// Experiment
//
// runBaseline():       numberOfRuns simulations from evenly spaced initial states
//                      (random for any runs beyond the largest cube <= numberOfRuns).
// runParameterSweep(): one simulation per value of parameterName, from the
//                      paper's common initial state (0.5, 0.5, 0.5).
// ---------------------------------------------------------------------------
class Experiment {
public:
    std::string name;
    std::string description;
    ModelParameters baseParameters;
    std::string parameterName;
    std::vector<double> parameterValues;
    int numberOfRuns;
    double duration;
    int samples;
    GameState sweepInitialState{0, 0.5, 0.5, 0.5};
    unsigned seed = 5110;
    std::optional<FloodConfiguration> flood;
    std::vector<double> eventIntensityValues;
    bool singleRun = false;

    Experiment(std::string name_, std::string description_, ModelParameters base,
               std::string paramName, std::vector<double> values, int runs,
               double duration_, int samples_)
        : name(std::move(name_)), description(std::move(description_)), baseParameters(base),
          parameterName(std::move(paramName)), parameterValues(std::move(values)),
          numberOfRuns(runs), duration(duration_), samples(samples_) {}

    std::vector<SimulationResult> runBaseline() const {
        Simulation sim(EvolutionaryGame(baseParameters), duration, sweepInitialState, samples,
                       1e-4, flood);
        return sim.runMultiple(numberOfRuns, seed);
    }

    std::vector<SimulationResult> runParameterSweep() const {
        std::vector<SimulationResult> results;
        for (double v : parameterValues) {
            ModelParameters p = baseParameters;
            p.setParameter(parameterName, v);
            Simulation sim(EvolutionaryGame(p), duration, sweepInitialState, samples);
            results.push_back(sim.run());
        }
        return results;
    }

    std::vector<SimulationResult> runEventIntensitySweep() const {
        std::vector<SimulationResult> results;
        for (double intensity : eventIntensityValues) {
            FloodConfiguration config = *flood;
            config.event.intensity = intensity;
            Simulation sim(EvolutionaryGame(baseParameters), duration, sweepInitialState,
                           samples, 1e-4, config);
            results.push_back(sim.run());
        }
        return results;
    }

    // Runs an event-intensity sweep, parameter sweep, single event, or baseline.
    std::vector<SimulationResult> run() const {
        if (!eventIntensityValues.empty()) return runEventIntensitySweep();
        if (!parameterName.empty()) return runParameterSweep();
        if (singleRun) {
            Simulation sim(EvolutionaryGame(baseParameters), duration, sweepInitialState,
                           samples, 1e-4, flood);
            return {sim.run()};
        }
        return runBaseline();
    }

    // Writes <dir>/<name>.json and <dir>/<name>.csv.
    void exportResults(const std::vector<SimulationResult>& results, const fs::path& dir) const {
        fs::create_directories(dir);
        const bool eventSweep = !eventIntensityValues.empty();
        const bool parameterSweep = !parameterName.empty();
        const bool sweep = eventSweep || parameterSweep;
        const std::string outputParameterName = eventSweep ? "floodIntensity" : parameterName;

        std::ofstream js(dir / (name + ".json"));
        js << "{\n  \"experiment\": \"" << name << "\",\n"
           << "  \"description\": \"" << description << "\",\n"
           << "  \"type\": \"" << (eventSweep ? "eventIntensitySweep" :
                                    parameterSweep ? "parameterSweep" :
                                    flood ? "disaster" : "baseline") << "\",\n"
           << "  \"parameterName\": " << (sweep ? "\"" + outputParameterName + "\"" : "null") << ",\n"
           << "  \"duration\": " << num(duration) << ",\n"
           << "  \"samples\": " << samples << ",\n"
           << "  \"baseParameters\": " << baseParameters.toJSON();
        if (flood) {
            js << ",\n  \"eventProfile\": {\"type\": \"flood\", \"deltas\": "
               << flood->deltas.toJSON() << ", \"recoveryDuration\": "
               << num(flood->recoveryDuration) << "},\n  \"seed\": " << seed;
        }
        js << ",\n  \"runs\": [\n";
        for (size_t i = 0; i < results.size(); ++i) {
            js << "    {\"run\": " << i;
            if (sweep)
                js << ", \"parameterValue\": "
                   << num(eventSweep ? eventIntensityValues[i] : parameterValues[i]);
            if (flood) {
                FloodConfiguration config = *flood;
                if (eventSweep) config.event.intensity = eventIntensityValues[i];
                js << ", \"event\": " << config.toJSON();
            }
            js << ", \"result\": " << results[i].toJSON() << "}"
               << (i + 1 < results.size() ? ",\n" : "\n");
        }
        js << "  ]\n}\n";

        // Long ("tidy") format: one row per (run, time step); easy to load with pandas.
        std::ofstream cs(dir / (name + ".csv"));
        cs << "run,parameter,value,t,x,y,z\n";
        for (size_t i = 0; i < results.size(); ++i) {
            const std::string prefix = std::to_string(i) + "," +
                (sweep ? outputParameterName + "," +
                    num(eventSweep ? eventIntensityValues[i] : parameterValues[i]) :
                    std::string("none,")) + ",";
            std::istringstream rows(results[i].toCSV());
            std::string line;
            std::getline(rows, line);  // skip per-result header
            while (std::getline(rows, line)) cs << prefix << line << "\n";
        }
    }
};

// Everything below is only the command-line program. Other programs (e.g.
// explore.cpp) can reuse the classes above with:
//   #define WATER_SIM_NO_MAIN
//   #include "simulation.cpp"
#ifndef WATER_SIM_NO_MAIN

// ---------------------------------------------------------------------------
// Self-check against the worked example in "Table 2. Formulas and what to plug in"
// ---------------------------------------------------------------------------
static bool selfCheck() {
    EvolutionaryGame g(ModelParameters::localScenario1());
    GameState s(0, 0.5, 0.5, 0.5);
    auto U = g.calculateExpectedPayoffs(s);
    auto avg = g.calculateAveragePayoffs(s);
    auto F = g.calculateDerivatives(s);
    const double expected[] = {15, -20, 40, -60, 20, -10, -2.5, -10, 5, 8.75, 25, 7.5};
    const double got[] = {U[0][0], U[0][1], U[1][0], U[1][1], U[2][0], U[2][1],
                          avg[0], avg[1], avg[2], F[0], F[1], F[2]};
    for (int i = 0; i < 12; ++i)
        if (std::fabs(expected[i] - got[i]) > 1e-9) {
            std::cerr << "Self-check failed at value " << i << ": expected " << expected[i]
                      << ", got " << got[i] << "\n";
            return false;
        }

    FloodConfiguration flood;
    flood.event = FloodEvent{0.2, 0.1, 1.0};
    flood.recoveryDuration = 0.2;
    Simulation floodSimulation(EvolutionaryGame(ModelParameters::localScenario1()),
                               0.6, GameState(0, 0.5, 0.5, 0.5), 10, 1e-4, flood);
    const ModelParameters before = floodSimulation.parametersAt(0.19);
    const ModelParameters active = floodSimulation.parametersAt(0.25);
    const ModelParameters halfway = floodSimulation.parametersAt(0.4);
    const ModelParameters recovered = floodSimulation.parametersAt(0.51);
    const double floodExpected[] = {
        40, 70, 60, 20, 50,
        50, 130, 170, 60, 50,
        45, 130, 115, 40, 60,
        40, 130, 60, 20, 70
    };
    const double floodGot[] = {
        before.Cm, before.Dm, before.Cs, before.Cv, before.B,
        active.Cm, active.Dm, active.Cs, active.Cv, active.B,
        halfway.Cm, halfway.Dm, halfway.Cs, halfway.Cv, halfway.B,
        recovered.Cm, recovered.Dm, recovered.Cs, recovered.Cv, recovered.B
    };
    for (size_t i = 0; i < sizeof(floodExpected) / sizeof(floodExpected[0]); ++i)
        if (std::fabs(floodExpected[i] - floodGot[i]) > 1e-9) {
            std::cerr << "Flood profile self-check failed at value " << i
                      << ": expected " << floodExpected[i] << ", got " << floodGot[i] << "\n";
            return false;
        }

    GameState floodState(0.25, 0.5, 0.5, 0.5);
    auto floodDerivatives = EvolutionaryGame(active).calculateDerivatives(floodState);
    if (!(floodDerivatives[0] > F[0] &&
          floodDerivatives[1] < F[1] &&
          floodDerivatives[2] < F[2])) {
        std::cerr << "Flood profile self-check failed: expected x growth to rise and y/z growth to fall\n";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------
static void printHelp() {
    std::cout <<
R"(Usage: water_sim [options]

With no sweep options, runs the paper's experiments (Figs. 1-5) and writes
<out>/fig1..fig5 .json/.csv.

Options:
  --out DIR           output directory                         (default: output)
  --duration T        simulated time for Figs. 3-5 / sweeps    (default: 0.15)
  --baseline-duration T  simulated time for Figs. 1-2          (default: 1.0)
  --samples N         recorded states per run                  (default: 50)
  --runs N            runs for Figs. 1-2 / baseline            (default: 125)
                      starts form an evenly spaced k x k x k grid (k^3 <= N);
                      any leftover runs start at random points
  --seed S            random seed for leftover starts          (default: 5110)

Custom experiment (instead of the paper figures):
  --name NAME         output file name                         (default: custom)
  --scenario 1|2      base parameter set                       (default: 2)
  --set P=V           override a base parameter (repeatable), e.g. --set Cv=30
  --sweep P           parameter to sweep (Rm Cm Dm B Rs Cs Ds E Dv Cv)
  --values a,b,c      values for the sweep
  --init x,y,z        initial state for sweeps                 (default: 0.5,0.5,0.5)
  --baseline          run the many-starting-points baseline instead of a sweep

Scheduled flood experiment (one event; overlapping events are not supported):
  --event flood@T:DURATION[:INTENSITY]
                      event start/duration in simulation-time units;
                      intensity is >= 0 (default: 1; values above 1 scale
                      payoff deltas above the reference level)
  --recovery-duration T
                      duration of gradual recovery                 (default: 0.1)
  --flood-delta P=V   override a provisional flood payoff delta (repeatable)
                      P is Cm, Dm, Cs, Cv, or B (recovery bonus)
  --event-intensity-values a,b,c
                      repeat the same event at each finite, non-negative intensity

The initial flood deltas at intensity 1 are Cm=10, Dm=60, Cs=110, Cv=40,
and recovery B=20. They are exploratory starting values, not calibrated data.
)";
}

static std::vector<double> parseList(const std::string& s) {
    std::vector<double> out;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) out.push_back(std::stod(item));
    return out;
}

static double parseFiniteDouble(const std::string& s, const std::string& option) {
    size_t parsed = 0;
    const double value = std::stod(s, &parsed);
    if (parsed != s.size() || !std::isfinite(value))
        throw std::invalid_argument("Invalid number for " + option + ": " + s);
    return value;
}

static FloodEvent parseFloodEvent(const std::string& spec) {
    const auto at = spec.find('@');
    if (at == std::string::npos || spec.substr(0, at) != "flood")
        throw std::invalid_argument("--event must use flood@TIME:DURATION[:INTENSITY]");

    std::vector<std::string> fields;
    std::stringstream ss(spec.substr(at + 1));
    std::string item;
    while (std::getline(ss, item, ':')) fields.push_back(item);
    if (fields.size() < 2 || fields.size() > 3)
        throw std::invalid_argument("--event must use flood@TIME:DURATION[:INTENSITY]");

    FloodEvent event;
    event.start = parseFiniteDouble(fields[0], "--event");
    event.duration = parseFiniteDouble(fields[1], "--event");
    if (fields.size() == 3) event.intensity = parseFiniteDouble(fields[2], "--event");
    return event;
}

static void validateFloodConfiguration(const FloodConfiguration& config, double duration) {
    const FloodEvent& event = config.event;
    if (event.start < 0 || event.duration <= 0 ||
        !std::isfinite(event.start + event.duration) ||
        event.start + event.duration > duration)
        throw std::invalid_argument(
            "Flood start and duration must place the complete event within --duration");
    if (!std::isfinite(event.intensity) || event.intensity < 0)
        throw std::invalid_argument("Flood intensity must be finite and non-negative");
    if (config.recoveryDuration <= 0 || !std::isfinite(config.recoveryDuration))
        throw std::invalid_argument("--recovery-duration must be finite and greater than 0");
    if (!std::isfinite(event.start + event.duration + config.recoveryDuration))
        throw std::invalid_argument("Flood recovery end time must be finite");
    for (double delta : {config.deltas.Cm, config.deltas.Dm, config.deltas.Cs,
                         config.deltas.Cv, config.deltas.recoveryB})
        if (delta < 0 || !std::isfinite(delta))
            throw std::invalid_argument("Flood payoff deltas must be finite and non-negative");
}

int main(int argc, char** argv) {
    fs::path outDir = "output";
    double duration = 0.15, baselineDuration = 1.0;
    int samples = 50, runs = 125;
    unsigned seed = 5110;
    std::string name = "custom", sweepParam;
    std::vector<double> values;
    std::vector<std::pair<std::string, double>> overrides;
    std::vector<double> init = {0.5, 0.5, 0.5};
    std::vector<double> eventIntensityValues;
    int scenario = 2;
    bool custom = false, baseline = false;
    bool recoveryDurationProvided = false;
    bool floodDeltaProvided = false;
    bool eventIntensityValuesProvided = false;
    std::optional<FloodEvent> floodEvent;
    FloodDeltas floodDeltas;
    double recoveryDuration = 0.1;

    try {
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            auto next = [&]() -> std::string {
                if (i + 1 >= argc) throw std::invalid_argument("Missing value after " + a);
                return argv[++i];
            };
            if (a == "--help" || a == "-h") { printHelp(); return 0; }
            else if (a == "--out") outDir = next();
            else if (a == "--duration") duration = std::stod(next());
            else if (a == "--baseline-duration") baselineDuration = std::stod(next());
            else if (a == "--samples") samples = std::stoi(next());
            else if (a == "--runs") runs = std::stoi(next());
            else if (a == "--seed") seed = static_cast<unsigned>(std::stoul(next()));
            else if (a == "--name") { name = next(); custom = true; }
            else if (a == "--scenario") { scenario = std::stoi(next()); custom = true; }
            else if (a == "--sweep") { sweepParam = next(); custom = true; }
            else if (a == "--values") { values = parseList(next()); custom = true; }
            else if (a == "--init") { init = parseList(next()); custom = true; }
            else if (a == "--baseline") { baseline = true; custom = true; }
            else if (a == "--event") {
                if (floodEvent) throw std::invalid_argument("Only one scheduled event is supported");
                floodEvent = parseFloodEvent(next());
                custom = true;
            }
            else if (a == "--recovery-duration") {
                recoveryDuration = parseFiniteDouble(next(), a);
                recoveryDurationProvided = true;
                custom = true;
            }
            else if (a == "--event-intensity-values") {
                eventIntensityValues = parseList(next());
                eventIntensityValuesProvided = true;
                custom = true;
            }
            else if (a == "--flood-delta") {
                std::string kv = next();
                const auto eq = kv.find('=');
                if (eq == std::string::npos)
                    throw std::invalid_argument("--flood-delta expects P=V");
                floodDeltas.set(kv.substr(0, eq),
                                parseFiniteDouble(kv.substr(eq + 1), a));
                floodDeltaProvided = true;
                custom = true;
            }
            else if (a == "--set") {
                std::string kv = next();
                auto eq = kv.find('=');
                if (eq == std::string::npos) throw std::invalid_argument("--set expects P=V");
                overrides.emplace_back(kv.substr(0, eq), std::stod(kv.substr(eq + 1)));
                custom = true;
            }
            else throw std::invalid_argument("Unknown option: " + a);
        }
        if (init.size() != 3) throw std::invalid_argument("--init expects x,y,z");
        if (scenario != 1 && scenario != 2)
            throw std::invalid_argument("--scenario must be 1 or 2");
        if (samples < 2 || runs < 1 || !std::isfinite(duration) ||
            !std::isfinite(baselineDuration) || duration <= 0 || baselineDuration <= 0)
            throw std::invalid_argument("Durations must be positive, samples at least 2, and runs at least 1");
        if (!floodEvent && (!eventIntensityValues.empty() || recoveryDurationProvided || floodDeltaProvided))
            throw std::invalid_argument("Flood options require --event");
        if (eventIntensityValuesProvided && eventIntensityValues.empty())
            throw std::invalid_argument("--event-intensity-values requires at least one value");
        if (!eventIntensityValues.empty() && (baseline || !sweepParam.empty()))
            throw std::invalid_argument("--event-intensity-values cannot be combined with --baseline or --sweep");
        for (double intensity : eventIntensityValues)
            if (!std::isfinite(intensity) || intensity < 0)
                throw std::invalid_argument(
                    "Event intensity values must be finite and non-negative");

        if (!selfCheck()) return 1;

        std::vector<Experiment> experiments;
        const auto S1 = ModelParameters::localScenario1();
        const auto S2 = ModelParameters::localScenario2();

        if (!custom) {
            experiments.emplace_back("fig1", "Scenario 1, evenly spaced initial states -> (0,1,1)",
                                     S1, "", std::vector<double>{}, runs, baselineDuration, samples);
            experiments.emplace_back("fig2", "Scenario 2, evenly spaced initial states -> (1,1,1)",
                                     S2, "", std::vector<double>{}, runs, baselineDuration, samples);
            experiments.emplace_back("fig3", "Impact of strict supervision cost Cm",
                                     S1, "Cm", std::vector<double>{40, 60, 90, -40, -20}, 1, duration, samples);
            experiments.emplace_back("fig4", "Impact of villager subsidy B (Scenario 2)",
                                     S2, "B", std::vector<double>{50, 35, 20, 10, 0}, 1, duration, samples);
            experiments.emplace_back("fig5", "Impact of enterprise pollution loss Ds (Scenario 2)",
                                     S2, "Ds", std::vector<double>{90, 60, 30}, 1, duration, samples);
        } else {
            ModelParameters base = (scenario == 1) ? S1 : S2;
            for (const auto& [k, v] : overrides) base.setParameter(k, v);
            if (!baseline && !floodEvent) {
                if (sweepParam.empty() || values.empty())
                    throw std::invalid_argument("Custom sweep needs --sweep and --values (or use --baseline)");
                base.getParameter(sweepParam);  // validates the name
            }
            if (floodEvent && !sweepParam.empty())
                throw std::invalid_argument("--event cannot be combined with --sweep");
            if (floodEvent && !values.empty())
                throw std::invalid_argument("--values cannot be combined with --event");
            if (!floodEvent && !eventIntensityValues.empty())
                throw std::invalid_argument("--event-intensity-values requires --event");

            std::optional<FloodConfiguration> flood;
            if (floodEvent) {
                flood = FloodConfiguration{*floodEvent, floodDeltas, recoveryDuration};
                validateFloodConfiguration(*flood, baseline ? baselineDuration : duration);
            }
            experiments.emplace_back(name, "Custom experiment", base,
                                     baseline ? "" : sweepParam, baseline ? std::vector<double>{} : values,
                                     runs, baseline ? baselineDuration : duration, samples);
            experiments.back().sweepInitialState = GameState(0, init[0], init[1], init[2]);
            experiments.back().flood = flood;
            experiments.back().eventIntensityValues = eventIntensityValues;
            experiments.back().singleRun = floodEvent.has_value() && !baseline &&
                sweepParam.empty() && eventIntensityValues.empty();
        }

        for (auto& e : experiments) {
            e.seed = seed;
            auto results = e.run();
            e.exportResults(results, outDir);
            std::cout << e.name << ": " << results.size() << " run(s) -> "
                      << (outDir / (e.name + ".json")).string() << ", "
                      << (outDir / (e.name + ".csv")).string() << "\n";
            const bool intensitySweep = !e.eventIntensityValues.empty();
            for (size_t i = 0; i < results.size() &&
                 (!e.parameterName.empty() || intensitySweep); ++i) {
                const auto& f = results[i].finalState;
                const std::string parameterName = intensitySweep ? "floodIntensity" : e.parameterName;
                const double parameterValue = intensitySweep
                    ? e.eventIntensityValues[i] : e.parameterValues[i];
                std::cout << "    " << parameterName << "=" << num(parameterValue)
                          << "  final (x,y,z) = (" << std::fixed << std::setprecision(3)
                          << f.x << ", " << f.y << ", " << f.z << ")\n" << std::defaultfloat;
            }
            if (e.flood && e.singleRun) {
                const auto& f = results.front().finalState;
                std::cout << "    final (x,y,z) = (" << std::fixed << std::setprecision(3)
                          << f.x << ", " << f.y << ", " << f.z << ")\n" << std::defaultfloat;
            }
        }
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}

#endif  // WATER_SIM_NO_MAIN
