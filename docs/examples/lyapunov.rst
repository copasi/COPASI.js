Lyapunov exponents
==================

Lyapunov exponents measure how fast nearby trajectories approach or leave
each other. Negative exponents mean the trajectories converge, an exponent
near zero belongs to an oscillation, and a positive exponent points to
chaotic dynamics. The snippets start from the linear pathway built in
:doc:`load-model`.

Settings
--------

The task "Lyapunov Exponents" is configured with ``getTaskSettings`` and
``setTaskSettings``. ``ExponentNumber`` is the number of exponents to
calculate (at most the number of independent variables), and
``DivergenceRequested`` adds the average divergence. The method settings set
the integration time and tolerances.

.. code-block:: javascript

    const task = copasi.TaskNames.LyapunovExponents;
    const settings = copasi.getTaskSettings(task);
    console.log(settings.problem);
    // { ExponentNumber: 3, DivergenceRequested: true, TransientTime: 0 }

    settings.problem.ExponentNumber = 2;
    settings.method["Overall time"] = 100;
    copasi.setTaskSettings(task, settings);  // true

The averaging starts at ``TransientTime``. When it differs from the model's
initial time, the time before it is left out of the average, so that a
trajectory can first reach its attractor.

Run the task
------------

``runLyapunov`` returns ``true`` when the exponents were calculated;
``getLyapunovResults`` returns them, their sum and the average divergence.

.. code-block:: javascript

    console.log(copasi.runLyapunov());  // true
    console.log(copasi.getLyapunovResults());
    // {
    //   status: 'success',
    //   exponents: [ -1.6495..., -4.8504... ],
    //   sum: -6.5000...,
    //   divergence: -6.5000...
    // }

For a linear system the exponents are the eigenvalues of the Jacobian (see
:doc:`steady-state`), and the sum and divergence its trace. ``divergence`` is
left out when ``DivergenceRequested`` is ``false``.

When the task fails, ``runLyapunov`` returns ``false`` and
``getLyapunovResults`` returns the reason:

.. code-block:: javascript

    settings.problem.ExponentNumber = 3;
    copasi.setTaskSettings(task, settings);
    console.log(copasi.runLyapunov());  // false
    console.log(copasi.getLyapunovResults().messages);
    // ... Only 2 exponents can be calculated for this model because the
    //     model has only 2 independent variables.
