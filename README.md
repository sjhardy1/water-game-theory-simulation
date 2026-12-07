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
- 
- 
3. Stretch goal: making a replayable environment

## Running the simulation (C++)
Build and run from the repository root:
```
g++ -std=c++17 -O2 -o water_sim src/simulation.cpp
./water_sim            # writes output/fig1..fig5 .json and .csv (paper's Figs. 1-5)
./water_sim --help     # time span, samples, seed, custom sweeps
```
Custom sweep example: `./water_sim --name cv30 --scenario 2 --set Cv=30 --sweep B --values 0,20,40`

**Output format** (for plotting):
- `<name>.csv`: one row per time step, columns `run,parameter,value,t,x,y,z`.
  Load with `pd.read_csv(...)` and group by `run` to get each trajectory.
  `parameter`/`value` say which swept value a run used (`none` for the many-starting-point runs of Figs. 1-2, which start on an evenly spaced 5x5x5 grid by default).
- `<name>.json`: the same data plus metadata (`description`, `type`, `duration`, `samples`,
  `baseParameters`, and per run `parameters`, `initialState`, `finalState`, `history`).

`x` = P(government strict supervision), `y` = P(enterprise compliant discharge), `z` = P(villagers full participation).
