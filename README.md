# water-game-theory-simulation
Project 26 CS 5110

Research Paper:
https://dl.acm.org/doi/10.1145/3786484.3786502

## Goals:
1. Match the results produced in the paper
- Make a class diagram (Cesar)
- Put in the variables (Spencer)
- Make the matrix and do the equations
- Package the results in a standardized format for displaying
- Display the results (Jacob)
2. Experiment with the parameters
- Jacob: What if we try to introduce the idea of natural disasters? They could happen at random or controlled intervals based on our study angle. Could they be used to anticipate outcomes? What if governments have a plan to rebalance things after the disaster happens?
- Spencer: What happens when we change the starting parameters?
3. Stretch goal: making a replayable environment

## Running the simulation (C++)
Build and run from the repository root:
```
g++ -std=c++17 -O2 -o water_sim src/simulation.cpp
./water_sim            # writes output/fig1..fig5 .json and .csv (paper's Figs. 1-5)
./water_sim --help     # time span, samples, seed, custom sweeps
```
Custom sweep example: `./water_sim --name cv30 --scenario 2 --set Cv=30 --sweep B --values 0,20,40`

**First disaster experiment (flood):**
```
./water_sim --name flood --scenario 1 --duration 0.4 --samples 101 --init 0.5,0.5,0.5 --event flood@0:0.03:1 --recovery-duration 0.15 --event-intensity-values 0,0.5,1,1.5,2
python src/Visualizer.py output/flood.json --time
```
The event starts at simulation time `0`, lasts `0.03`, and has intensity 1.
The intensity sweep repeats that schedule at each listed intensity. Use `--help`
for `--flood-delta P=V` overrides. The provisional intensity-1 flood deltas are
`Cm=10`, `Dm=60`, `Cs=110`, `Cv=40`, and a recovery-only `B=20`; these are
exploratory values, not calibrated data. During the flood, `Cm`, `Dm`, `Cs`, and
`Cv` are shifted immediately. `Cm`, `Cs`, and `Cv` return linearly to baseline
during recovery; the increased `Dm` remains as the government's supervision
incentive. The villager bonus `B` ramps up through recovery and stays elevated.
The event and recovery windows are shaded blue and orange in JSON time plots.
Intensity is a finite, non-negative multiplier: values above 1 scale the payoff
deltas above the current intensity-1 reference (for example, intensity 2 doubles
them). Those values are exploratory extrapolations, not calibrated flood severities.

This first increment supports one scheduled flood at a time. Random timing,
overlapping/repeated events, and the other disaster profiles are not implemented
yet. Event duration and recovery are measured in simulation-time units; the
model does not currently map those units to days. Keep `--duration` long enough
to observe the recovery period.

**Output format** (for plotting):
- `<name>.csv`: one row per time step, columns `run,parameter,value,t,x,y,z`.
  Load with `pd.read_csv(...)` and group by `run` to get each trajectory.
  `parameter`/`value` say which swept value a run used (`none` for the many-starting-point runs of Figs. 1-2, which start on an evenly spaced 5x5x5 grid by default).
- `<name>.json`: the same data plus metadata (`description`, `type`, `duration`, `samples`,
  `baseParameters`, and per run `parameters`, `initialState`, `finalState`, `history`).
  Flood experiments additionally include the applied event profile, seed, and per-run event timing/intensity.

**Plotting:**
Install the plotting dependencies once with `python -m pip install matplotlib numpy`.
```
python src/Visualizer.py output/fig1.json            # 3-D phase portrait
python src/Visualizer.py output/fig1.json --rotate   # spinning 3-D view
python src/Visualizer.py output/fig4.csv --time      # x, y, z vs time + average settle time
```
`--time` draws three 2-D graphs (x, y and z against time). A dashed line on each marks the average
time runs take to reach their asymptote: the moment after which a run stays within `--tol`
(default 0.01) of its final value. The overall average for all three is in the title, and the
per-player numbers are printed to the terminal. Runs still moving when the simulation ends, and runs
that never move, are left out of the average and counted in red. If many runs are still moving,
rerun `water_sim` with a longer `--duration`.

## Parameter exploration (C++)
```
g++ -std=c++17 -O2 -o water_explore src/explore.cpp
./water_explore                    # both experiments on Scenario 2
./water_explore boundaries --scenario 1 --params Cm,B --range B=0:100
./water_explore optimize --vary B,Ds,Cm --max-tries 5 --target 1,1,1
./water_explore --help
```
- **boundaries**: varies one parameter at a time from the base scenario, scans its range, and uses
  bisection to find the exact values where the end state changes. Each configuration is run from a
  3x3x3 grid of starting states, so if different starts end in different places the end state shows
  as e.g. `(0,1,1)|(1,1,1)`. Output: `boundaries.json`, `boundaries.csv` (one row per boundary),
  `boundaries_scan.csv` (end state at every scanned value).
- **optimize**: searches for the parameters giving the shortest mean time until all three
  probabilities settle (within `--tol` of their end values, averaged over the starting grid), while
  still reaching `--target`. It respects the paper's assumptions (non-negative values except Cm;
  Rm > Cm, Rs > Cs, B > Cv) unless `--no-paper-constraints` is given. A parameter that keeps
  improving in the same direction for `--max-tries` moves in a row is frozen and reported as
  "still improving toward ±infinity". Output: `optimization.json` (summary + every evaluation),
  `optimization.csv` (one row per evaluation).
- **map**: end state on a 2-D grid of two parameters, e.g.
  `./water_explore map --scenario 1 --set Cv=60 --map-x Cs=0:300 --map-y Ds=0:300`.
  Output: `map_P_Q.csv` (one row per cell) for plotting phase diagrams.

End states are written `(x,y,z)`: `1`/`0` = first/second strategy, `m` = stays mixed, `c` = cycles
forever, and `A|B` = depends on the starting state. See [TIPPING_POINTS.md](TIPPING_POINTS.md) for results.

`x` = P(government strict supervision), `y` = P(enterprise compliant discharge), `z` = P(villagers full participation).
