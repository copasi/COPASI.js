Sensitivities
=============

Sensitivities measure how much a result (the *effect*, e.g. a steady-state
concentration) changes when a value of the model (the *cause*, e.g. a rate
constant) changes. Scaled sensitivities are relative: 1 means a 1 % change
of the cause changes the effect by 1 %. The snippets start from the linear
pathway built in :doc:`load-model`. The settings use the same keys as
COPASI's Python package basico.

Settings
--------

``getSensitivitySettings`` returns the task "Sensitivities" (also through
``getTaskSettings("Sensitivities")``):

.. code-block:: javascript

    console.log(copasi.getSensitivitySettings());
    // {
    //   update_model: false,
    //   scheduled: false,
    //   method: { 'Delta factor': 0.001, 'Delta minimum': 1e-12, name: 'Sensitivities Method' },
    //   sub_task: 'Steady State',
    //   effect: 'Non-Constant Concentrations of Species',
    //   cause: 'All Parameter Values',
    //   secondary_cause: 'Not Set'
    // }

- ``sub_task``: what is computed before the derivatives are taken:
  ``Evaluation`` (the model as it is), ``Steady State``, ``Time Series``
  (values at the end time), ``Parameter Estimation``, ``Optimization`` or
  ``Cross Section``.
- ``effect``, ``cause``, ``secondary_cause``: an object list as COPASI shows
  it, such as ``Non-Constant Concentrations of Species``, ``Concentration
  Fluxes of Reactions``, ``Local Parameter Values`` or ``All Parameter
  Values``, or a single object given by its display name (``[S2]``,
  ``(v3).k1``, ``[X0]_0``) or CN. A secondary cause gives second
  derivatives; ``Not Set`` removes it.

``setSensitivitySettings`` changes only the keys given. Lists that do not
fit the subtask, unknown names and subtasks return ``false`` and change
nothing; the reason is in ``getMessages()``. The effect cannot be ``Not
Set``.

Which names a subtask accepts depends on the subtask. ``getSensitivityOptions``
lists them, for the current subtask or the one given:

.. code-block:: javascript

    console.log(copasi.getSensitivityOptions());
    // {
    //   sub_task: 'Steady State',
    //   sub_tasks: [ 'Evaluation', 'Steady State', 'Time Series',
    //                'Parameter Estimation', 'Optimization', 'Cross Section' ],
    //   effects: [
    //     'Single Object',
    //     'All Variables of the model',
    //     'Non-Constant Concentrations of Species',
    //     'Non-Constant Numbers of Species',
    //     'Concentration Rates',
    //     'Particle Rates',
    //     'Non-Constant Global Quantity Values',
    //     'Concentration Fluxes of Reactions',
    //     'Particle Fluxes of Reactions',
    //     'Real part of eigenvalues of the reduced jacobian',
    //     'Imaginary part of eigenvalues of the reduced jacobian'
    //   ],
    //   causes: [ 'Not Set', 'Single Object', 'Local Parameter Values',
    //             'All Parameter Values', 'Initial Concentrations' ]
    // }

    console.log(copasi.getSensitivityOptions('Optimization').effects);
    // [ 'Single Object' ]

``Single Object`` stands for one object, given by its display name or CN.
``secondary_cause`` accepts the names of ``causes``. An unknown subtask
returns ``{}``.

Run the task
------------

``runSensitivities`` returns ``true`` on success; ``getSensitivityResults``
returns the scaled and unscaled sensitivities, and the summarized ones when
the effect is a list:

.. code-block:: javascript

    copasi.setSensitivitySettings({
        sub_task: "Steady State",
        effect: "Non-Constant Concentrations of Species",
        cause: "Local Parameter Values",
    });  // true
    console.log(copasi.runSensitivities());  // true

    const results = copasi.getSensitivityResults();
    console.log(results.scaled);
    // {
    //   dimensions: [
    //     { description: 'Target functions, Non-Constant Concentrations of Species',
    //       names: [ '[S1]', '[S2]' ] },
    //     { description: 'Variables 1, Local Parameter Values',
    //       names: [ '(v1).k1', '(v1).k2', '(v2).k1', '(v2).k2', '(v3).k1' ] }
    //   ],
    //   values: [
    //     [ 1.000, -0.250, -0.749, 0.187, -0.187 ],
    //     [ 1.000, -0.250,  0.250, -0.062, -0.937 ]
    //   ]
    // }

``values[i][j]`` is the sensitivity of ``dimensions[0].names[i]`` to
``dimensions[1].names[j]``: here, ``[S2]`` falls by 0.94 % when ``(v3).k1``
rises by 1 %. There is one dimension for each of effect, cause and secondary
cause that has more than one element, so the result can have from 0 to 3
dimensions; read ``dimensions`` rather than assume a matrix.

``summarized`` is the 2-norm over the effects, one value per cause:

.. code-block:: javascript

    console.log(results.summarized.values);
    // [ 1.414, 0.353, 0.790, 0.198, 0.955 ]

Single objects
--------------

With a single effect and cause the result has no dimension and ``values`` is
a number. ``getScaledSensitivities``, ``getUnscaledSensitivities`` and
``getSummarizedSensitivities`` return one part of the results (``null``
when there is none); ``true`` runs the task first:

.. code-block:: javascript

    copasi.setSensitivitySettings({ effect: "[S2]", cause: "(v3).k1" });
    console.log(copasi.getScaledSensitivities(true));
    // { dimensions: [], values: -0.9366... }
    console.log(copasi.getUnscaledSensitivities().values);  // -7.805...
    console.log(copasi.getSummarizedSensitivities());       // null

Errors
------

.. code-block:: javascript

    copasi.setSensitivitySettings({ effect: "Initial Concentrations" });  // false
    console.log(copasi.getMessages());
    // ... 'Initial Concentrations' is not available as effect for the sub_task Steady State

When a run fails, ``runSensitivities`` returns ``false`` and
``getSensitivityResults`` returns ``{ status: 'error', messages }``.
