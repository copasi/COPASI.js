Running a time course
=====================

The snippets start from the linear pathway built in :doc:`load-model`
(``copasi`` holds it; S1 and S2 start at 0).

Simulate
--------

``simulateEx2D(startTime, endTime, numPoints)`` returns one row per time point:
time first, then the selected values (by default the floating species).

.. code-block:: javascript

    const rows = copasi.simulateEx2D(0, 10, 11);
    console.log(rows[0]);   // [ 0, 0, 0 ]
    console.log(rows[1]);   // [ 1, 41.40..., 17.82... ]
    console.log(rows[10]);  // [ 10, 49.99..., 24.99... ]   (time, S1, S2)

``simulateEx`` runs the same simulation and returns an object with the column
titles and the data by column. Its ``status`` is ``"error"`` (with
``messages``) if the run failed.

.. code-block:: javascript

    copasi.reset();
    const result = copasi.simulateEx(0, 10, 11);
    console.log(result.status);      // success
    console.log(result.titles);      // [ 'Time', 'S1', 'S2' ]
    console.log(result.columns[1]);  // the 11 values of S1

Continue or start over
----------------------

Each run continues from where the previous one ended. Call ``reset`` to start
again from the initial values.

.. code-block:: javascript

    copasi.simulateEx2D(0, 10, 11);              // S1 ends near 50
    console.log(copasi.simulateEx2D(10, 20, 2)); // continues: starts at S1 = 50 at time 10
    copasi.reset();
    console.log(copasi.simulateEx2D(0, 10, 2));  // starts at S1 = 0 again

Choose the output
-----------------

``selectionList`` sets the columns. Use COPASI display names: ``[S1]`` is the
concentration of S1, ``(v3).Flux`` the flux of reaction v3.

.. code-block:: javascript

    copasi.selectionList = ["Time", "[S1]", "(v3).Flux"];
    copasi.reset();
    console.log(copasi.simulateEx2D(0, 10, 3));
    // [ [ 0, 0, 0 ], [ 5, 49.98..., 74.97... ], [ 10, 49.99..., 74.99... ] ]

Change settings for one run
---------------------------

``simulateYaml`` takes task settings and initial values for a single run;
``copasi.timeCourseSettings`` shows the available settings.

.. code-block:: javascript

    copasi.reset();
    const run = copasi.simulateYaml({
        problem: { Duration: 5, StepNumber: 5 },
        initial_values: { S1: 50 },
    });
    console.log(run.columns[0]);  // [ 0, 1, 2, 3, 4, 5 ]

Stochastic simulation
---------------------

``setMethod`` chooses the simulation method; ``copasi.TC`` lists the common
ones. COPASI simulates stochastically only with irreversible reactions, so
first split the reversible ones with ``convertToIrreversible``.

.. code-block:: javascript

    copasi.convertToIrreversible();
    copasi.setMethod(copasi.TaskNames.TimeCourse, copasi.TC.DIRECT_METHOD);
    copasi.reset();
    console.log(copasi.simulateEx2D(0, 10, 3));
    // e.g. [ [ 0, 0, 0 ], [ 5, 46, 25 ], [ 10, 53, 21 ] ]   (particle numbers)
