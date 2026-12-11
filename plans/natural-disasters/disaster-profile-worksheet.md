# Natural-Disaster Profile Worksheet

Fill out one section per event type. A blank or `TBD` is fine when you want to
discuss an item before choosing it. The answers will define how each disaster
changes the simulation's payoffs; they are not claims about physical water
volume or infrastructure unless those are added to the model later.

## Existing payoff parameter reference

These are the parameters currently used by `ModelParameters` and
`PayOffMatrix` in [src/simulation.cpp](../../src/simulation.cpp). The
descriptions below reflect how each term enters the current payoff matrix;
they are not extra variables in the simulation.

| Parameter | Current role in payoff matrix |
|---|---|
| `Rm` | Government payoff benefit term in compliant-discharge cases |
| `Cm` | Cost subtracted from government payoff when it chooses strict supervision |
| `Dm` | Penalty subtracted from government payoff in polluting/non-strict cases |
| `B` | Government subsidy cost; added to villager payoff in full-participation cases |
| `Rs` | Enterprise payoff benefit term in compliant-discharge cases |
| `Cs` | Cost subtracted from enterprise payoff when discharge is compliant |
| `Ds` | Penalty subtracted from enterprise payoff in polluting cases |
| `E` | Villager payoff benefit term when villagers fully participate and enterprises comply |
| `Dv` | Penalty subtracted when enterprises pollute and/or villagers choose limited participation |
| `Cv` | Cost subtracted from villager payoff in full-participation cases |

Current strategy probabilities are `x` = government strict supervision,
`y` = enterprise compliant discharge, and `z` = villagers' full participation.
The model has no direct conservation, water-storage, infrastructure-repair, or
fire-response strategy. If a disaster's main effect needs one of those, note
that limitation rather than forcing it into a misleading payoff change.

### How to fill in a payoff change

For each affected parameter, specify either an additive change (`baseline +
delta * intensity`) or a multiplier (`baseline * multiplier(intensity)`).
State the direction and value, or provide a formula/table if the effect is
nonlinear. Use one row per parameter. Leave unused rows blank.

Pick an intensity scale that is meaningful to you, such as a normalized
`0..1` severity scale. Say what the endpoints mean. The actual values can be
calibrated later; consistency and rationale matter first.

---

## Drought

**Starting idea from the experiment notes:** water scarcity shifts priorities
toward conservation and rationing.

### Intended event and model representation

- What real-world condition does this profile represent?
  - **Your notes:**  
- Which current strategy decisions should respond, and why?
  - **Your notes:** [Write here]
- Is the current payoff-only representation adequate, or would this need an
  explicit water/conservation strategy?
  - **Your notes:** [Write here]

### Payoff changes

| Parameter | Change type (delta / multiplier / other) | Direction and value/formula | Intensity range or levels | Rationale |
|---|---|---|---|---|
|  |  |  |  |  |
|  |  |  |  |  |
|  |  |  |  |  |

- Does intensity scale every listed change linearly?
  - **Your notes:** [Write here]
- Are any parameters capped or constrained?
  - **Your notes:** [Write here]

### Timing and recovery

- Typical event duration or duration range:
- Should the payoff shock start immediately, or ramp up?
- Government's post-drought plan (return to baseline or a distinct policy
  change):
- Recovery duration and shape (for example, linear return to baseline):
- What should happen if another event begins before recovery finishes?

### Expected behavior and evidence

- Expected direction of change in `x`, `y`, and `z`:
- Desired post-recovery equilibrium/state (for example, scenario 1 `(0,1,1)`
  or scenario 2 `(1,1,1)`):
- What result would count as the drought shock changing convergence?
- Rationale, data, or references supporting these choices:

---

## Flood

**Starting idea from the experiment notes:** excess water shifts priorities
toward distribution and management of surplus water.

### Intended event and model representation

- What real-world condition does this profile represent?
  - **Your notes:** To differentiate from other disasters that focus on freshwater reserves from diminishing, this profile focuses on excess water (due to heavy rainfall or snowmelt) that causes flooding and requires water management and distribution.
- Which current strategy decisions should respond, and why?
  - **Your notes:** I'm thinking that water quality will be affected because water will be getting into more places than it should. The government will need to supervise more, but it will be more expensive because there's lots for them to focus on. Enterprises will also be costed more to make sure that they are not polluting the water, but they'll be tempted to not comply due to the added costs. Villagers will be affected because they will have to deal with the flooding and may not be able to participate fully in the water management. In addition, maybe they've been able to collect enough fresh water from clean sources so they are less incentivized to supervise the enterprises.
- Is the current payoff-only representation adequate, or would this need an
  explicit distribution/storage strategy?
  - **Your notes:** I think for the sake of the assignment, we will not implement distribution/storage strategies, but we will note that this is a limitation of the current model. The current payoff-only representation is adequate for the purposes of this assignment, but it does not capture the full complexity of the real-world situation.

### Payoff changes

| Parameter | Change type (delta / multiplier / other) | Direction and value/formula | Intensity range or levels | Rationale |
|---|---|---|---|---|
| `Cm` | Additive | `+ 10 * I` (initial test value) | `I` from 0 to 1 | More work makes strict supervision costlier; this alone pushes `x` down. |
| `Dm` | Additive, retained after flood | `+ 60 * I` (initial test value) | `I` from 0 to 1 | Greater consequences of weak supervision when pollution occurs; pushes `x` up and represents the government's sustained supervision focus. |
| `Cs` | Additive | `+ 110 * I` (initial test value) | `I` from 0 to 1 | Higher cost of compliant treatment/handling can make enterprises less compliant, pushing `y` down. |
| `Cv` | Additive | `+ 40 * I` (initial test value) | `I` from 0 to 1 | Flood disruption makes villagers' full participation harder, pushing `z` down. |
| `B` | Additive, during recovery only | `+ 20 * I * R` (initial test value; `R` runs from 0 to 1 during recovery) | Recovery progress | Increased government bonus/subsidy supports villager participation during recovery. Applying it during the flood would push against the expected decrease in `z`. |

- Does intensity scale every listed change linearly?
  - **Your notes:** Use linear scaling with normalized intensity `I` from 0 (no shock) to 1 (a chosen severe-flood reference). The initial deltas are exploratory and should be revised after inspecting results.
- Are any parameters capped or constrained?
  - **Your notes:** Not sure.
  - **Implementation note:** The CLI accepts any finite, non-negative intensity.
    Values above 1 extrapolate the linear payoff scaling beyond the intensity-1
    severe-flood reference; they are exploratory and not calibrated severities.

**Why this is a starting point:** In the current model, the directions are
governed by

- `F(x) = x(1-x) * ((1-y)(Rm+Dm) - Cm)`
- `F(y) = y(1-y) * (Rs-Cs+(x+z-xz)Ds)`
- `F(z) = z(1-z) * (B-Cv)`

So the proposed `Cm` and `Dm` changes represent the tension between higher
supervision costs and a stronger incentive for the government to supervise.
For a fixed state, their combined change in the `x` growth term is
`(1-y) * delta_Dm - delta_Cm`; `delta_Dm` must be large enough relative to
`delta_Cm` for the event to push `x` upward. The `Cs` increase supports the
expected decrease in `y`; increasing `Ds` would instead encourage compliance.
The `Cv` increase supports the expected decrease in `z`. During recovery, keep
the `Dm` increase as the government's sustained supervision focus and ramp the
`B` bonus upward to support villager participation.

These are directional hypotheses with provisional first-run magnitudes, not
calibrated values. Adjust them after inspecting the results. The model also
does not represent water quality, alternative clean-water sources, or
villagers supervising enterprises as separate state variables or strategies;
those parts of the flood story remain limitations rather than direct payoff
controls.

### Timing and recovery

- Typical event duration or duration range: 1-3 days - I'm not sure how that translates to simulation time, but I think that the flood will be a short-term event that will have a long-term effect on the water management system.
- Should the payoff shock start immediately, or ramp up?: It should start immediately, and have some lasting affect.
- Government's post-flood plan (return to baseline or a distinct policy
  change): The government will have to focus on supervision and increased bonus for villagers.
- Recovery duration and shape (for example, linear return to baseline): It would be a gradual process
- What should happen if another event begins before recovery finishes?: I think for the sake of the assignment, we will not implement this, but we will note that this is a limitation of the current model. The current payoff-only representation is adequate for the purposes of this assignment, but it does not capture the full complexity of the real-world situation.

### Expected behavior and evidence

- Expected direction of change in `x`, `y`, and `z`: I expect that due to the increased stress on everyone, the government will be more strict, enterprises will be less compliant, and villagers will be less participatory. This is because the government will have to focus on managing the flood and ensuring that water is distributed properly, which will require more supervision. Enterprises will be tempted to cut corners and not comply with regulations in order to save money, and villagers will be less able to participate fully in water management due to the flooding. So I expect that `x` will increase, `y` will decrease, and `z` will decrease.
- Desired post-recovery equilibrium/state:
- What result would count as the flood shock changing convergence?
- Rationale, data, or references supporting these choices:

---

## Earthquake

**Starting idea from the experiment notes:** infrastructure damage shifts
priorities toward repair and rebuilding.

### Intended event and model representation

- What real-world condition does this profile represent?
  - **Your notes:** [Write here]
- Which current strategy decisions should respond, and why?
  - **Your notes:** [Write here]
- Is the current payoff-only representation adequate, or would this need an
  explicit infrastructure/repair strategy?
  - **Your notes:** [Write here]

### Payoff changes

| Parameter | Change type (delta / multiplier / other) | Direction and value/formula | Intensity range or levels | Rationale |
|---|---|---|---|---|
|  |  |  |  |  |
|  |  |  |  |  |
|  |  |  |  |  |

- Does intensity scale every listed change linearly?
  - **Your notes:** [Write here]
- Are any parameters capped or constrained?
  - **Your notes:** [Write here]

### Timing and recovery

- Typical event duration or duration range:
- Should the payoff shock start immediately, or ramp up?
- Government's post-earthquake plan (return to baseline or a distinct policy
  change):
- Recovery duration and shape (for example, linear return to baseline):
- What should happen if another event begins before recovery finishes?

### Expected behavior and evidence

- Expected direction of change in `x`, `y`, and `z`:
- Desired post-recovery equilibrium/state:
- What result would count as the earthquake shock changing convergence?
- Rationale, data, or references supporting these choices:

---

## Wildfire

**Starting idea from the experiment notes:** firefighting increases emergency
water demand; infrastructure damage may also shift priorities toward repair.

### Intended event and model representation

- What real-world condition does this profile represent?
  - **Your notes:** [Write here]
- Which current strategy decisions should respond, and why?
  - **Your notes:** [Write here]
- Should wildfire be one combined profile or separate fire-response and
  infrastructure-damage effects?
  - **Your notes:** [Write here]
- Is the current payoff-only representation adequate, or would this need an
  explicit firefighting/infrastructure strategy?
  - **Your notes:** [Write here]

### Payoff changes

| Parameter | Change type (delta / multiplier / other) | Direction and value/formula | Intensity range or levels | Rationale |
|---|---|---|---|---|
|  |  |  |  |  |
|  |  |  |  |  |
|  |  |  |  |  |

- Does intensity scale every listed change linearly?
  - **Your notes:** [Write here]
- Are any parameters capped or constrained?
  - **Your notes:** [Write here]

### Timing and recovery

- Typical event duration or duration range:
- Should the payoff shock start immediately, or ramp up?
- Government's post-wildfire plan (return to baseline or a distinct policy
  change):
- Recovery duration and shape (for example, linear return to baseline):
- What should happen if another event begins before recovery finishes?

### Expected behavior and evidence

- Expected direction of change in `x`, `y`, and `z`:
- Desired post-recovery equilibrium/state:
- What result would count as the wildfire shock changing convergence?
- Rationale, data, or references supporting these choices:

---

## Shared experiment settings

If all four profiles should use the same test protocol, fill this once. Note
any profile-specific exceptions in that profile's section.

- Scenario(s) to compare (scenario 1, scenario 2, or both):
- Initial strategy probabilities (`x,y,z`):
- Event timing to test (fixed time, random rate, or both):
- Event durations to test:
- Intensity values to compare:
- Recovery plans/durations to compare:
- Random seed(s) and number of runs:
- Distance/tolerance used to classify return to the desired state:
- Any additional measures or outcomes to record:
