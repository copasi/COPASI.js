Parameter scan
==============

The parameter scan task runs a subtask, such as a steady state or a time
course, for many values of model parameters. The snippets start from the
linear pathway built in :doc:`load-model`. The settings use the same keys as
COPASI's Python package basico.

Scan items
----------

A scan has a list of items. Each item is one of:

- ``scan``: a model value over ``num_steps`` intervals from ``min`` to
  ``max`` (``log`` for logarithmic spacing), or over explicit ``values``;
- ``repeat``: runs everything below it ``num_steps`` times;
- ``random``: draws a model value from a ``distribution`` (``uniform``:
  ``min`` to ``max``; ``normal``: mean ``min``, standard deviation ``max``;
  ``poisson``: mean ``min``; ``gamma``: shape ``min``, scale ``max``);
- ``parameter_set``: applies the model's ``parameter_sets`` one after the
  other.

Items are nested: for each value of the first item, all values of the second
are processed, and so on. The subtask runs at every point. ``item`` is the
display name of the value to change, e.g. ``[X0]_0`` for the initial
concentration of ``X0`` or ``(v3).k1`` for a local parameter.

.. code-block:: javascript

    copasi.setScanSettings({
        subtask: copasi.TaskNames.SteadyState,
        scan_items: [{ item: "[X0]_0", values: [50, 100, 200] }],
    });  // true

    console.log(copasi.getScanItems());
    // [
    //   {
    //     type: 'scan', num_steps: 0, log: false, min: 0, max: 1,
    //     values: [ 50, 100, 200 ], use_values: true,
    //     item: '[X0]_0',
    //     cn: 'CN=Root,Model=Linear pathway,Vector=Compartments[cell],...'
    //   }
    // ]

``getScanSettings`` returns the whole task (also through
``getTaskSettings("Scan")``); ``setScanSettings`` changes only the keys
given, and ``scan_items`` replaces all items. ``setScanItems`` and
``addScanItem`` replace or append items. Invalid settings return ``false``,
change nothing, and the reason is in ``getMessages()``.

``output_specification`` says when the subtask writes output: any of
``"Before"``, ``"During"`` and ``"After"``. Empty, the scan writes one row
after each subtask run. When the subtask changes and no
``output_specification`` is given, it is set as in COPASI: ``["During"]``
for a time course (and cross section), empty for all other subtasks, which
write nothing during their run.

Run the scan
------------

``runScan`` runs the task and returns the values of the names given (default:
the selection list), one column per name. Names are display names, the names
the selection list accepts, or COPASI CNs (``CN=Root,Model=...``), such as
the ``cn`` of a scan item:

.. code-block:: javascript

    console.log(copasi.runScan(["[X0]_0", "[S1]", "[S2]"]));
    // {
    //   status: 'success',
    //   num_variables: 3,
    //   recorded_steps: 3,
    //   titles: [ '[X0]_0', '[S1]', '[S2]' ],
    //   run_starts: [ 0 ],
    //   columns: [ [ 50, 100, 200 ], [ 25, 50, 100 ], [ 12.5, 25, 50 ] ]
    // }

Scan items need only ``item``; ``cn`` is used when ``item`` is missing or
does not resolve. Record the scanned value too: a subtask run that fails (for example, no
steady state is found) writes no row, and the scan goes on; the result then
has the COPASI messages in ``messages``.

A logarithmic scan over a rate constant, with 2 intervals (3 values):

.. code-block:: javascript

    copasi.setScanItems([{ item: "(v3).k1", num_steps: 2, min: 1, max: 100, log: true }]);
    console.log(copasi.runScan(["(v3).k1", "[S2]"]).columns);
    // [ [ 1, 10.000..., 100.000... ], [ 66.666..., 7.843..., 0.798... ] ]

Random sampling inside a repeat draws a new value for every run:

.. code-block:: javascript

    copasi.setScanItems([
        { type: "repeat", num_steps: 100 },
        { type: "random", item: "(v3).k1", distribution: "uniform", min: 2, max: 4 },
    ]);
    const result = copasi.runScan(["(v3).k1", "[S2]"]);
    console.log(result.recorded_steps);  // 100

Time courses
------------

With a time-course subtask (output ``["During"]`` by default) the result
holds every time point of every run. ``run_starts`` gives the row
where each run starts. Settings passed to ``runScan`` are applied first:

.. code-block:: javascript

    copasi.setTaskSettings(copasi.TaskNames.TimeCourse,
        { problem: { Duration: 2, StepNumber: 4, OutputStartTime: 0 } });

    const runs = copasi.runScan(["Time", "[S1]"], {
        subtask: copasi.TaskNames.TimeCourse,
        scan_items: [{ item: "[X0]_0", values: [50, 100] }],
    });
    console.log(runs.run_starts);  // [ 0, 5 ]
    console.log(runs.columns[0]);  // [ 0, 0.5, 1, 1.5, 2, 0, 0.5, 1, 1.5, 2 ]

The time course writes only the points from its ``OutputStartTime`` on.

Errors
------

.. code-block:: javascript

    copasi.setScanSettings({ subtask: "Elementary Flux Modes" });  // false
    console.log(copasi.getMessages());
    // ... setScanSettings: 'Elementary Flux Modes' is not a valid subtask

    console.log(copasi.runScan(["[X0]_0", "[S3]"]));
    // { status: 'error', messages: 'cannot resolve output: [S3]' }
