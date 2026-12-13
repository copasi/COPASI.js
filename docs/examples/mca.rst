Metabolic control analysis
==========================

The snippets start from the linear pathway built in :doc:`load-model`.

Compute the coefficients
------------------------

``computeMca`` finds the steady state and computes elasticities and control
coefficients there. It returns ``false`` if that failed.

.. code-block:: javascript

    console.log(copasi.computeMca());  // true

Flux control coefficients
-------------------------

Each result has ``rows``, ``columns`` and ``values``. Pass ``true`` for the
scaled coefficients, ``false`` for the unscaled ones.

.. code-block:: javascript

    const fcc = copasi.getFluxControlCoefficients(true);
    console.log(fcc.rows);       // [ '(v1)', '(v2)', '(v3)' ]
    console.log(fcc.columns);    // [ '(v1)', '(v2)', '(v3)', "'Summation Error'" ]
    console.log(fcc.values[0]);  // [ 0.75, 0.1875, 0.0625, 0 ]

Most of the control over the pathway flux lies with the first step. The
coefficients sum to 1 (the summation theorem); the last column shows how far
the computed values are from that.

Concentration control coefficients and elasticities
---------------------------------------------------

.. code-block:: javascript

    const ccc = copasi.getConcentrationControlCoefficients(true);
    console.log(ccc.rows);       // [ 'S1', 'S2' ]
    console.log(ccc.values[0]);  // [ 0.75, -0.5625, -0.1875, 0 ]

    const elasticities = copasi.getElasticities(true);
    console.log(elasticities.rows);     // [ '(v1)', '(v2)', '(v3)' ]
    console.log(elasticities.columns);  // [ 'S1', 'S2' ]
    console.log(elasticities.values);
    // [ [ -0.333..., 0 ], [ 1.333..., -0.333... ], [ 0, 1 ] ]

The ``...2D`` versions (for example ``getFluxControlCoefficients2D(true)``)
return only the values. ``copasi.mcaSettings`` shows and sets the method
settings.
