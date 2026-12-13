Computing a steady state
========================

The snippets start from the linear pathway built in :doc:`load-model`.

Find the steady state
---------------------

``steadyState`` returns how close the state found is to a steady state (0 or
close to it means found). ``getSteadyStateStatus`` says whether COPASI found
one. The getters then return the values at the steady state.

.. code-block:: javascript

    copasi.steadyState();
    console.log(copasi.getSteadyStateStatus());
    // A steady state with given resolution was found.

    console.log(copasi.floatingSpeciesNames);           // [ 'S1', 'S2' ]
    console.log(copasi.floatingSpeciesConcentrations);  // [ 50, 25 ]
    console.log(copasi.reactionRates);                  // [ 75, 75, 75 ]

At the steady state all three reactions carry the same flux.

By default the steady state becomes the new initial state of the model, and
later simulations start from it (``reset`` does not undo this). To keep the
initial state, pass ``false`` as the second argument:

.. code-block:: javascript

    copasi.steadyState(true, false);  // stability analysis, do not update the model

Stability
---------

With the first argument ``true`` (the default) COPASI also analyses the
stability of the steady state. ``eigenValues2D`` gives the eigenvalues of the
Jacobian as ``[real, imaginary]`` pairs; negative real parts mean the steady
state is stable.

.. code-block:: javascript

    console.log(copasi.eigenValues2D);  // [ [ -1.649..., 0 ], [ -4.850..., 0 ] ]
    console.log(copasi.getStabilityAnalysis());
    // KINETIC STABILITY ANALYSIS
    // ...
    // This state is asymptotically stable.

``copasi.jacobian`` returns the Jacobian with row and column names;
``jacobian2D`` returns only the numbers.
