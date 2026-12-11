
import json
import random

from matplotlib import animation
import matplotlib.pyplot as plt
import numpy as np


fig = None
ax = None

AXIS_LABELS = {
    'x': 'X (strict supervision)',
    'y': 'Y (compliant discharge)',
    'z': 'Z (full participation)',
}


# Creates a fresh 3-D figure (called before each 3-D plot, so the time-series
# view doesn't open an empty 3-D window, and repeated plots don't share one).
def new_3d_axes():
    global fig, ax
    fig = plt.figure()
    ax = fig.add_subplot(projection='3d')

    #set axes limits and labels
    ax.set_xlim(0, 1)
    ax.set_ylim(0, 1)
    ax.set_zlim(0, 1)
    ax.set_xlabel(AXIS_LABELS['x'])
    ax.set_ylabel(AXIS_LABELS['y'])
    ax.set_zlabel(AXIS_LABELS['z'])


# Each run is stored as [x_list, y_list, z_list, parameter_value, t_list].
#
# mode="3d"   (default) draws the 3-D phase portrait.
# mode="time" draws x, y and z against time as three 2-D graphs, with the
#             average time the runs take to settle on their asymptote.
#             `tol` is how close (in probability) a run must stay to its final
#             value to count as settled.


# It's expected that JSON files contain a "runs" key, which maps to a list runs objects.
# Each run contains a "history" list of objects with keys "t", "x", "y", and "z".
def from_json(file, rotate=True, mode="3d", tol=0.01):
    data = []
    events = []
    parameter_found = None
    with open(file, 'r') as f:
        json_data = json.load(f)
        if 'parameterName' in json_data:
            parameter_found = json_data['parameterName']
    for run in json_data['runs']:
        run_data = run['result']['history']
        x = [point['x'] for point in run_data]
        y = [point['y'] for point in run_data]
        z = [point['z'] for point in run_data]
        t = [point['t'] for point in run_data]
        parameter_value = run.get('parameterValue', None)
        data.append([x, y, z, parameter_value, t])
        events.append(run.get('event'))

    print(f"Loaded {len(data)} runs from JSON.")
    decide_graph_type(parameter_found, data, rotate, mode, tol, events)


# CSV columns: run,parameter,value,t,x,y,z
def from_csv(file, rotate=True, mode="3d", tol=0.01):
    data = []
    parameter_found = "none"

    for line in open(file):
        if line.startswith('run'):
            continue
        parts = line.strip().split(',')
        run_id = int(parts[0])
        parameter = parts[1]
        if parameter != "none":
            if parameter_found not in ("none", parameter):
                print(f"Warning: Found a two different parameters '{parameter}' in the CSV file. Expected '{parameter_found}'.")
            parameter_found = parameter
        value = float(parts[2]) if parts[2] != '' else None
        t = float(parts[3])
        x = float(parts[4])
        y = float(parts[5])
        z = float(parts[6])

        # Ensure the data list is long enough to hold the current run
        while len(data) <= run_id:
            data.append([[], [], [], None, []])  # x, y, z, parameter value, t

        data[run_id][0].append(x)
        data[run_id][1].append(y)
        data[run_id][2].append(z)
        data[run_id][3] = value
        data[run_id][4].append(t)

    print(f"Loaded {len(data)} runs from CSV.")
    decide_graph_type(parameter_found, data, rotate, mode, tol)


def decide_graph_type(parameter_found, data, rotate=True, mode="3d", tol=0.01, events=None):
    if parameter_found == "none":
        parameter_found = None
    if mode == "time":
        print("Plotting probabilities over time.")
        plot_probabilities(data, parameter_name=parameter_found, tol=tol, events=events)
        return
    new_3d_axes()
    if parameter_found is not None:
        print(f"Plotting results for parameter: {parameter_found}.")
        compare_results(data, rotate, parameter_name=parameter_found)
    else:
        print("Plotting linear data.")
        plot_multiple_runs(data, rotate)


def set_normal_view():
        # Set the initial view without rotation
        elev = azim = roll = 0
        azim = -130
        elev = 30
        # Update the axis view and title
        ax.view_init(elev, azim, roll)


# Rotate the axes and update
def animate(angle):
    # Normalize the angle to the range [-180, 180] for display
    angle_norm = (angle + 180) % 360 - 180

    # Cycle through a full rotation of elevation, then azimuth, roll, and all
    elev = azim = roll = 0

    azim = angle_norm
    elev = 30

    # Update the axis view and title
    ax.view_init(elev, azim, roll)


def plot_trajectory(simulation_results, rotate=True):
    
    x = simulation_results[0]
    y = simulation_results[1]
    z = simulation_results[2]
    color = (random.random(), random.random(), random.random())
    ax.plot(x, y, z, c=color, label='custom curve in (x, z)')


def plot_points(points, rotate=True, parameter_name="Parameter Name"):
    x = points[0]
    y = points[1]
    z = points[2]
    parameter_value = points[3]
    color = (random.random(), random.random(), random.random())
    ax.scatter(x, y, z, color=color, label=parameter_name + '' + str(parameter_value))
    ax.legend()


# Time at which a run reaches its asymptote: the first moment after which it
# stays within `tol` of its final value. Returns None if the run is still
# moving at the end (it changed by more than `tol` over the last 10% of the
# simulation), because then the true asymptote wasn't reached yet.
def settle_time(t, values, tol=0.01):
    t = np.asarray(t)
    values = np.asarray(values)
    final = values[-1]

    tail_start = np.searchsorted(t, t[-1] - 0.1 * (t[-1] - t[0]))
    if np.ptp(values[tail_start:]) > tol:
        return None

    outside = np.nonzero(np.abs(values - final) > tol)[0]
    if len(outside) == 0:
        return float(t[0])
    return float(t[min(outside[-1] + 1, len(t) - 1)])


# Plots x, y and z against time as three stacked 2-D graphs (the UML's
# plotProbabilities). Each graph has a dashed line at the average settle time
# over all runs; for small sweeps each run's own settle time is also marked.
def plot_probabilities(list_of_runs, parameter_name=None, tol=0.01, events=None):
    time_fig, axes = plt.subplots(3, 1, sharex=True, figsize=(9, 9))
    is_sweep = parameter_name is not None
    mark_each_run = len(list_of_runs) <= 10
    unique_events = {}
    for event in events or []:
        if not event or event.get('type') != 'flood':
            continue
        key = (event['start'], event['eventEnd'], event['recoveryEnd'])
        unique_events[key] = event

    system_settle = [0.0] * len(list_of_runs)   # per run: time until all three settled
    print(f"\nTime to reach asymptote (within {tol} of final value):")

    for i, (key, a) in enumerate(zip(['x', 'y', 'z'], axes)):
        if list_of_runs:
            t_start, t_end = list_of_runs[0][4][0], list_of_runs[0][4][-1]
            for event in unique_events.values():
                start = max(t_start, event['start'])
                event_end = min(t_end, event['eventEnd'])
                recovery_end = min(t_end, event['recoveryEnd'])
                if event_end > start:
                    a.axvspan(start, event_end, color='tab:blue', alpha=0.12,
                              label='flood shock' if i == 0 else '_nolegend_')
                recovery_start = max(t_start, event['eventEnd'])
                if recovery_end > recovery_start:
                    a.axvspan(recovery_start, recovery_end, color='tab:orange', alpha=0.12,
                              label='flood recovery' if i == 0 else '_nolegend_')

        settle_times = []
        stationary = 0   # runs that start on their asymptote and never move
        for r, run in enumerate(list_of_runs):
            values, t = run[i], run[4]
            color = plt.cm.tab10(r % 10) if is_sweep else plt.cm.viridis(r / max(1, len(list_of_runs) - 1))
            label = f"{parameter_name}={run[3]:g}" if (is_sweep and i == 0) else None
            a.plot(t, values, color=color, linewidth=1.5 if is_sweep else 0.8,
                   alpha=1.0 if is_sweep else 0.6, label=label)

            s = settle_time(t, values, tol)
            if s is None or system_settle[r] is None:
                system_settle[r] = None
            else:
                system_settle[r] = max(system_settle[r], s)
            if s is not None and s == t[0]:
                stationary += 1   # already at its asymptote; would drag the average to 0
            elif s is not None:
                settle_times.append(s)
                if mark_each_run:
                    a.plot(s, np.interp(s, t, values), 'o', color=color, markersize=5)

        unsettled = len(list_of_runs) - len(settle_times) - stationary
        if settle_times:
            mean = float(np.mean(settle_times))
            a.axvline(mean, color='black', linestyle='--', linewidth=1.2,
                      label=f"avg settle t = {mean:.3g} ({len(settle_times)}/{len(list_of_runs)} runs)")
            print(f"  {key}: average {mean:.4g}, min {min(settle_times):.4g}, "
                  f"max {max(settle_times):.4g}  ({len(settle_times)}/{len(list_of_runs)} runs settled)")
        else:
            print(f"  {key}: no run settled before the simulation ended")
        notes = []
        if unsettled:
            notes.append(f"{unsettled} run(s) still moving at the end")
        if stationary:
            notes.append(f"{stationary} run(s) never moved")
        if notes:
            print(f"     ({'; '.join(notes)}; not in the average)")
            a.text(0.99, 0.04, "; ".join(notes) + "; not in the average",
                   transform=a.transAxes, ha='right', fontsize=8, color='firebrick')

        a.set_ylim(-0.03, 1.03)
        a.set_ylabel(AXIS_LABELS[key])
        a.grid(alpha=0.3)
        a.legend(loc='center right', fontsize=8)

    axes[-1].set_xlabel('Time t')

    settled = [s for s in system_settle if s is not None]
    title = "Strategy probabilities over time"
    if unique_events:
        title += "\nFlood shock (blue), recovery (orange)"
    if settled:
        overall = float(np.mean(settled))
        title += f"\nAverage time until all three settle: {overall:.3g} ({len(settled)}/{len(list_of_runs)} runs)"
        print(f"  all three: average {overall:.4g}  ({len(settled)}/{len(list_of_runs)} runs settled)")
    time_fig.suptitle(title)
    time_fig.tight_layout()
    plt.show()


def compare_results(list_of_runs, rotate=True, parameter_name="Parameter Name"):
    for run in list_of_runs:
        plot_points(run, rotate=False, parameter_name=parameter_name)

    if(rotate):
        ani = animation.FuncAnimation(fig, animate, interval=25, frames=360*4)
    else:
        set_normal_view()
    plt.show()



def plot_multiple_runs(list_of_runs, rotate=True):
    for run in list_of_runs:
        plot_trajectory(run, rotate=False)

    if(rotate):
        ani = animation.FuncAnimation(fig, animate, interval=25, frames=360*4)
    else:
        set_normal_view()
    plt.show()




if __name__ == "__main__":
    import argparse
    import sys

    if len(sys.argv) == 1:
        # Original default behaviour
        csv_file = 'output/fig1.csv'
        data_from_csv = from_csv(csv_file, rotate=False)

        json_file = 'output/fig1.json'
        data_from_json = from_json(json_file, rotate=True)
    else:
        parser = argparse.ArgumentParser(description="Plot water_sim results.")
        parser.add_argument("file", help="a .json or .csv file written by water_sim")
        parser.add_argument("--time", action="store_true",
                            help="plot x, y, z against time (3 graphs) with average settle time")
        parser.add_argument("--tol", type=float, default=0.01,
                            help="how close to its final value a run must stay to count as settled (default 0.01)")
        parser.add_argument("--rotate", action="store_true", help="spin the 3-D plot")
        args = parser.parse_args()

        mode = "time" if args.time else "3d"
        loader = from_csv if args.file.lower().endswith(".csv") else from_json
        loader(args.file, rotate=args.rotate, mode=mode, tol=args.tol)