# Implementation Plan: Natural-Disaster Events in the Water Simulation

**Date**: 2026-12-11 | **Spec**: [JacobExperiment.md](../../JacobExperiment.md)

## Summary

Add stochastic and scheduled natural-disaster events to the existing C++17
simulation. Events temporarily change payoff parameters in the evolutionary
game, allowing the existing replicator dynamics to show how the strategy
probabilities respond. Provide profiles for drought, flood, earthquake, and
wildfire; a configurable post-event recovery response; reproducible random
event generation; and output that makes event timing and convergence behavior
inspectable.

The first implementation should model disasters as payoff shocks, not as
physical changes to water volume, infrastructure, or population. Those state
variables and corresponding strategies do not exist in the current model.
Baseline runs with no events must retain their current results and output
compatibility.

The initial implementation slice is deliberately limited to one scheduled
flood event and its intensity sweep. Random timing, other disaster profiles,
and multiple/overlapping events are deferred until the flood results are
reviewed.

## Requirements Extracted from the Experiment Notes

- **REQ-001**: Support disasters at user-specified simulation times.
- **REQ-002**: Support disasters at random intervals and make random runs
  reproducible with the existing seed option.
- **REQ-003**: Model drought, flood, earthquake, and wildfire as changes to
  game payoff weights/parameters that represent their distinct pressures.
- **REQ-004**: Support a government recovery/rebalancing plan after a disaster.
- **REQ-005**: Evaluate whether shock strength changes convergence and whether
  the trajectories can return to the desired equilibria.

## Technical Context

**Language/Version**: C++17; Python 3 for the existing visualizer  
**Primary dependencies**: C++ standard library; existing Python plotting
dependencies for `src/Visualizer.py`  
**Storage**: JSON and CSV files written under `output/`  
**Testing**: Existing C++ `selfCheck()`; no separate test directory or test
runner was found  
**Target platform**: Existing command-line application  
**Constraints**:

- The payoff matrix is built from `ModelParameters`; `EvolutionaryGame`
  currently holds one fixed parameter set.
- `Simulation` integrates the replicator equations with fixed-step RK4.
- Existing trajectories and visualizations use `t,x,y,z`; current JSON and CSV
  output should remain readable by `src/Visualizer.py`.
- Strategy probabilities are expected to remain between `0` and `1`.
- The existing `--seed` controls random baseline initial states and should
  also seed random event timing without changing existing runs that do not use
  random events. Use an independent deterministic random stream for event
  timing so enabling events does not perturb randomized initial states.

## Constitution Check

No `constitution.md` was found. The plan follows existing project constraints
and does not introduce a new runtime dependency or change the current game
strategies. Recheck if project principles are added before implementation.

## Applied Guidelines

No technology migration guidelines apply. Follow the existing C++17,
command-line option, JSON/CSV, and standard-library patterns in
`src/simulation.cpp`.

## Proposed Modeling Decisions for Review

1. **Represent events as temporary payoff-parameter profiles.** Each event
   type applies a documented set of parameter deltas or multipliers, scaled by
   event intensity. Keep the affected parameters explicit in the event
   metadata. This uses the model's existing payoff vocabulary and avoids
   implying that a strategy probability directly represents water volume or
   infrastructure condition.
2. **Use a bounded event timeline.** An event has a type, start time, duration,
   and intensity. The first implementation accepts one event and rejects
   multiple/overlapping events; handling overlaps is deferred. Integrator steps
   must split at event boundaries so a shock is applied at the requested time
   rather than smeared across an RK4 step.
3. **Use seeded exponential waiting times for random events.** A Poisson event
   process, controlled by a rate (events per unit simulation time), provides
   random intervals while working with the existing seed. Record generated
   event times in output.
4. **Represent government rebalancing as a recovery profile.** After an event
   ends, interpolate its payoff adjustments back to baseline over a configured
   recovery duration. This models a planned return of priorities without
   adding a new policy state or an ungrounded control strategy.
5. **Treat equilibrium as a measured outcome, not a guarantee.** Compare
   post-recovery trajectories with the no-disaster target for the selected
   scenario, and report distance/convergence status. Sweep event intensity to
   identify behavior changes; do not assume there is one universal threshold.

**Decision needed before implementation:** The notes describe each disaster's
qualitative priorities but do not specify which existing payoff parameters
should move, by how much, or whether the changes should be additive or
multiplicative. Agree on and document the four profile mappings and their
default strengths before implementing REQ-003. The proposed Poisson timing and
recovery interpolation are defaults for review, not fixed scientific claims.
Use the [disaster profile worksheet](./disaster-profile-worksheet.md) to record
the mappings, expected outcomes, and recovery assumptions.

**CLI shape to review:** use repeatable
`--event TYPE@TIME[:DURATION[:INTENSITY]]` and
`--random-event TYPE@RATE[:DURATION[:INTENSITY]]` options; `RATE` is events per
simulation-time unit. Use `--seed` for random schedules and an event-intensity
sweep option (for example, `--event-intensity-values a,b,c`) to compare
outcomes at a fixed event schedule. Exact spelling can follow the existing
CLI conventions during implementation.

## Implementation Steps

### Phase 1: Foundational event model

#### Step 1.1: Define event and profile data
- **Requirements**: REQ-001, REQ-003, REQ-004
- **Description**: Introduce event/profile representations in
  `src/simulation.cpp` for type, timing, duration, intensity, parameter
  adjustments, and recovery duration. Keep the baseline `ModelParameters`
  immutable and derive effective parameters from the active event timeline.
- **Acceptance**: A no-event simulation uses the same base parameters at every
  integration step; invalid event types, times, durations, and intensities
  produce clear command-line errors.

#### Step 1.2: Evaluate time-varying payoffs in RK4
- **Requirements**: REQ-001, REQ-003, REQ-004
- **Description**: Make payoff evaluation use the effective parameters at each
  RK4 evaluation time. Split integration steps at event/recovery boundaries
  while preserving the requested recorded sample times and the invariant
  that `x,y,z` remain between `0` and `1`.
- **Acceptance**: A scheduled event takes effect at its exact configured
  simulation time; trajectories remain finite and bounded.

### Phase 2: Event controls and profiles

#### Step 2.1: Add CLI controls and seeded event generation
- **Requirements**: REQ-001, REQ-002
- **Description**: Extend `printHelp()` and `main()` in
  `src/simulation.cpp` with a scheduled flood option and intensity sweep. Keep
  all existing CLI invocations working. Seeded random event generation is
  deferred.
- **Acceptance**: The event starts at the configured time, an intensity sweep
  uses the same schedule for every run, and invalid settings return a clear
  command-line error.

#### Step 2.2: Implement disaster payoff profiles
- **Requirements**: REQ-003
- **Description**: Implement the provisional flood payoff mapping in
  `src/simulation.cpp`, with intensity scaling and CLI overrides. Defer drought,
  earthquake, and wildfire until their profiles are reviewed. Do not add a
  water quantity or infrastructure state in this phase.
- **Acceptance**: Flood intensity changes only `Cm`, `Dm`, `Cs`, and `Cv`
  during the event and scales the configured shock linearly.

#### Step 2.3: Implement government recovery response
- **Requirements**: REQ-004
- **Description**: Apply the configured post-event recovery profile in
  `src/simulation.cpp`. Fade the temporary `Cm`, `Cs`, and `Cv` shock
  adjustments back to baseline over its recovery duration. Retain the `Dm`
  supervision incentive and ramp the `B` recovery bonus up linearly as the
  government's post-flood policy. Reject multiple events rather than implement
  overlap handling.
- **Acceptance**: Temporary flood shock parameters fade to baseline, the `Dm`
  and `B` policy changes persist after recovery, and output distinguishes event
  and recovery periods.

#### Step 2.4: Add event-intensity experiments
- **Requirements**: REQ-005
- **Description**: Extend the experiment runner in `src/simulation.cpp` to run
  the same scheduled event profile over a list of intensities, export each
  result separately, and identify the tested intensity in the existing sweep
  metadata.
- **Acceptance**: A single command compares multiple strengths of an otherwise
  identical event schedule and initial state.

### Phase 3: Analysis outputs and documentation

#### Step 3.1: Export event and convergence metadata
- **Requirements**: REQ-002, REQ-005
- **Description**: Extend experiment JSON metadata in `src/simulation.cpp` to
  record the event schedule, profile parameters, random seed, and recovery
  configuration. Preserve existing `history` fields and CSV columns; add
  compatible event annotations or metadata without removing existing fields.
- **Acceptance**: Existing JSON/CSV consumers still load legacy fields; event
  data is sufficient to reproduce and interpret each run.

#### Step 3.2: Visualize events and compare outcomes
- **Requirements**: REQ-005
- **Description**: Update `src/Visualizer.py` to optionally mark event and
  recovery intervals on time plots. Compare event runs against baseline
  scenario outcomes and report convergence/distance after recovery.
- **Acceptance**: Legacy input files still plot unchanged; event timing is
  visible on time plots, and unsettled runs are not mislabeled as converged.

#### Step 3.3: Document CLI usage and experiment method
- **Requirements**: REQ-001, REQ-002, REQ-003, REQ-004, REQ-005
- **Description**: Update `README.md` with scheduled/random examples,
  reproducibility, event-profile interpretation, recovery behavior, and the
  limits of the payoff-shock approximation.
- **Acceptance**: A user can reproduce a scheduled event, a random event, and
  an intensity comparison from the README instructions.

## Task Breakdown

- [x] T001 [Plan:1.1] Define flood event, profile, recovery, and validation data structures in `src/simulation.cpp`.
- [x] T002 [Plan:1.2] Update payoff evaluation and RK4 integration to honor flood event and recovery boundaries in `src/simulation.cpp`.
- [x] T003 [Plan:2.1] Add the single scheduled flood CLI option, validation, help text, and intensity controls in `src/simulation.cpp`.
- [x] T004 [Plan:2.2] Implement the provisional flood payoff mapping and configurable deltas in `src/simulation.cpp`.
- [x] T005 [Plan:2.3] Implement the post-flood recovery policy and reject unsupported multiple events in `src/simulation.cpp`.
- [x] T006 [Plan:2.4] Add flood-intensity sweeps for a fixed schedule in `src/simulation.cpp`.
- [x] T007 [Plan:3.1] Export flood event profile, timing, intensity, and seed metadata without removing the existing JSON/CSV contract.
- [x] T008 [Plan:3.2] Add flood/recovery annotations to JSON time plots in `src/Visualizer.py`.
- [x] T009 [Plan:3.3] Document flood CLI usage, provisional values, and modeling limitations in `README.md`.
- [x] T010 [Plan:1.1,1.2,2.1,2.2,2.3,2.4,3.1,3.2] Extend the existing self-check and verify no-event output parity, event effects, recovery, intensity comparisons, and CLI validation.

Random event timing and drought, earthquake, and wildfire profiles remain
deferred. No stochastic or multiple-event support is claimed by this first
implementation slice.

## Requirement Mapping

| REQ ID | Description | Plan Items | Implementation Evidence |
|--------|-------------|------------|------------------------|
| REQ-001 | Schedule an event at a specified simulation time | 1.1, 1.2, 2.1 | `src/simulation.cpp`: event parsing and time-aware integration |
| REQ-002 | Generate reproducible random event intervals | 2.1, 3.1 | `src/simulation.cpp`: seeded generation and exported schedule |
| REQ-003 | Represent four disaster types as payoff changes | 1.1, 2.2 | `src/simulation.cpp`: documented type profiles |
| REQ-004 | Support a government post-event rebalancing plan | 1.1, 2.3 | `src/simulation.cpp`: recovery profile |
| REQ-005 | Measure convergence changes and return toward scenario equilibria | 2.4, 3.1, 3.2 | `src/simulation.cpp`, `src/Visualizer.py`: intensity sweep, event metadata, and outcome analysis |

## Testing Strategy

- **No-event compatibility**: compare representative existing scenario output
  and self-check values with the current implementation.
- **Scheduled event timing**: verify parameter values immediately before,
  during, and after event and recovery boundaries.
- **Random reproducibility**: same seed and options must generate the same
  schedule; a different seed should be allowed to generate a different one.
- **Profile behavior**: verify each reviewed type changes only its declared
  parameters and scales consistently with intensity.
- **Recovery**: verify temporary shock parameters return to baseline, verify
  the `Dm` and `B` policy changes persist, and verify the CLI rejects
  unsupported multiple events.
- **Numerical behavior**: ensure RK4 results stay finite and strategy
  probabilities remain between `0` and `1`.
- **Analysis/output**: test JSON/CSV backward compatibility, event metadata,
  and convergence classification for both converged and still-moving runs.
- **CLI/documentation**: exercise help, scheduled-event, random-event, and
  intensity-sweep examples after implementation.

## Project Structure

```text
src/
  simulation.cpp       # event profiles, CLI, time-varying simulation, outputs
  Visualizer.py        # event-aware time plots and convergence comparison
README.md              # usage and model limitations
plans/
  natural-disasters/
    plan.md
    checkpoints/
      spec-to-plan.yaml
      plan-to-tasks.yaml
```
