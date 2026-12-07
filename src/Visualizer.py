
import json
import random

from matplotlib import animation
import matplotlib.pyplot as plt
import numpy as np


fig = plt.figure()
ax = fig.add_subplot(projection='3d')

#set axes limits and labels
ax.set_xlim(0, 1)
ax.set_ylim(0, 1)
ax.set_zlim(0, 1)
ax.set_xlabel('X')
ax.set_ylabel('Y')
ax.set_zlabel('Z')


# It's expected that JSON files contain a "runs" key, which maps to a list runs objects.
# Each run contains a "history" list of objects with keys "x", "y", and "z", each mapping to a list of coordinates. 
def from_json(file, rotate=True):
    data = []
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
        parameter_value = run.get('parameterValue', None)
        data.append([x, y, z, parameter_value])

    print(f"Loaded {len(data)} runs from JSON.")
    decide_graph_type(parameter_found, data, rotate)


# CSV columns: run,parameter,value,t,x,y,z
def from_csv(file, rotate=True):
    data = []
    parameter_found = "none"

    for line in open(file):
        if line.startswith('run'):
            continue
        parts = line.strip().split(',')
        run_id = int(parts[0])
        parameter = parts[1]
        if parameter != "none":
            if parameter != parameter_found:
                print(f"Warning: Found a two different parameters '{parameter}' in the CSV file. Expected '{parameter_found}'.")
                parameter_found = parameter
            parameter_found = parameter
        if parts[2] != '':
            value = float(parts[2])
        t = float(parts[3])
        x = float(parts[4])
        y = float(parts[5])
        z = float(parts[6])

        # Ensure the data list is long enough to hold the current run
        while len(data) <= run_id:
            data.append([[], [], []])  # Initialize x, y, z lists for this run

        data[run_id][0].append(x)
        data[run_id][1].append(y)
        data[run_id][2].append(z)
        if parameter_found != "none":
            data[run_id].append(value)  # Append the parameter value to the run's data

    print(f"Loaded {len(data)} runs from CSV.")
    decide_graph_type(parameter_found, data, rotate)


def decide_graph_type(parameter_found, data, rotate=True):
    if parameter_found != "none" and parameter_found is not None:
        print(f"Plotting results for parameter: {parameter_found}.")
        compare_results(data, rotate, parameter_name=parameter_found)
    else:
        print("Plotting linear data.")
        plot_multiple_runs(data, rotate)


def set_normal_view():
        # Set the initial view without rotation
        elev = azim = roll = 0
        azim = -130
        elev = 10
        # Update the axis view and title
        ax.view_init(elev, azim, roll)


# Rotate the axes and update
def animate(angle):
    # Normalize the angle to the range [-180, 180] for display
    angle_norm = (angle + 180) % 360 - 180

    # Cycle through a full rotation of elevation, then azimuth, roll, and all
    elev = azim = roll = 0

    azim = angle_norm
    elev = 10

    # Update the axis view and title
    ax.view_init(elev, azim, roll)


def plot_trajectory(simulation_results, rotate=True):
    
    x = simulation_results[0]
    y = simulation_results[1]
    z = simulation_results[2]
    color = (random.random(), random.random(), random.random())
    ax.plot(x, y, z, zdir='y', c=color, label='custom curve in (x, z)')


def plot_points(points, rotate=True, parameter_name="Parameter Name"):
    x = points[0]
    y = points[1]
    z = points[2]
    parameter_value = points[3]
    color = (random.random(), random.random(), random.random())
    ax.scatter(x, y, z, c=color, label=parameter_name + '' + str(parameter_value))
    ax.legend()


# Not sure what this function should be. Included it because it's in the UML diagram
def plot_probabilities():
    pass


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
    csv_file = 'output/fig3.csv' 
    data_from_csv = from_csv(csv_file, rotate=True)

    json_file = 'output/fig3.json'
    data_from_json = from_json(json_file, rotate=True)