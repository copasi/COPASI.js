Elementary flux modes
=====================

An elementary flux mode is a minimal set of reactions that can carry a flux
at steady state: no reaction can be left out without stopping the flux.
Together, the modes describe all routes through the network. The snippets
start from the linear pathway built in :doc:`load-model`.

Compute the modes
-----------------

``getElementaryFluxModes`` runs the task "Elementary Flux Modes" and returns
one entry per mode:

.. code-block:: javascript

    const modes = copasi.getElementaryFluxModes();
    console.log(modes);
    // [
    //   {
    //     index: 0,
    //     reaction_name: [ '1 * v1', '1 * v2', '1 * v3' ],
    //     reversible: false,
    //     net_reaction: 'X0 -> X1',
    //     internal_species: 'S1, S2',
    //     reactions: [
    //       { name: 'v1', coefficient: 1 },
    //       { name: 'v2', coefficient: 1 },
    //       { name: 'v3', coefficient: 1 }
    //     ]
    //   }
    // ]

- ``reaction_name``: the reactions of the mode, one ``coefficient * name``
  per reaction (coefficients rounded to integers);
- ``reactions``: the same reactions with the exact coefficients;
- ``reversible``: whether the mode can also run backwards (only when all its
  reactions are reversible);
- ``net_reaction``: what the mode converts overall;
- ``internal_species``: the species the mode balances.

A second route
--------------

A reaction from ``S1`` straight to ``X1`` adds a second mode that bypasses
``S2``:

.. code-block:: javascript

    copasi.applyModelChanges({
        reactions: [{ op: "create", name: "v4", scheme: "S1 -> X1" }],
    });

    for (const mode of copasi.getElementaryFluxModes())
        console.log(mode.reaction_name.join(" + "), ":", mode.net_reaction);
    // 1 * v1 + 1 * v4 : X0 -> X1
    // 1 * v1 + 1 * v2 + 1 * v3 : X0 -> X1

For the brusselator (``brusselator.cps`` in ``example_files``), the two modes
are ``R1 + R4`` (``A -> E``) and ``R2 + R3`` (``B -> D``).

When the task fails, the result is an empty array and ``getMessages()``
returns the reason. A model without reactions has no modes.
