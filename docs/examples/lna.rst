Linear noise approximation
==========================

The linear noise approximation (LNA) estimates the size of the random
fluctuations of the species around a stable steady state. The snippets start
from the linear pathway built in :doc:`load-model`.

Run the LNA
-----------

COPASI computes the LNA only for models with irreversible reactions. Split
the reversible ones with ``convertToIrreversible`` first; it returns the
changed model.

.. code-block:: javascript

    const irreversible = copasi.convertToIrreversible();
    console.log(irreversible.reactions.map((r) => r.scheme));
    // [ 'S2 -> X1', 'X0 -> S1', 'S1 -> X0', 'S1 -> S2', 'S2 -> S1' ]

    console.log(copasi.runLNA());  // true

With reversible reactions ``runLNA`` returns ``false``, and
``copasi.getMessages()`` explains why.

Read the results
----------------

``getLNAResults`` returns the covariance matrix of the species, plus the
reduced covariance and B matrices of the independent species. Each matrix has
``rows``, ``columns`` and ``values``.

.. code-block:: javascript

    const lna = copasi.getLNAResults(false);
    console.log(lna.status);  // Steady State found.

    const covariance = lna.covariance_matrix;
    console.log(covariance.rows);    // [ 'S1', 'S2' ]
    console.log(covariance.values);  // [ [ 50, 0 ], [ 0, 25 ] ]   (rounded)

The variances equal the mean particle numbers at the steady state (50 and 25),
as expected for a pathway of first-order reactions: the particle numbers are
Poisson distributed. ``getLNAResults(true)`` returns the scaled matrices.
