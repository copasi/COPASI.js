Conserved moieties
==================

A conserved moiety is a weighted sum of species that no reaction changes,
such as the total amount of an enzyme in its free and bound forms. COPASI
finds them from the stoichiometry and uses them to make one species of each
moiety dependent on the others. ``getMoieties`` returns them; no task has to
run.

The linear pathway of the other examples has no conserved moieties, so this
page builds an enzyme reaction:

.. code-block:: javascript

    import createCpsModule, { COPASI } from "@copasi/copasijs";

    const copasi = new COPASI(await createCpsModule());
    copasi.newModel();
    copasi.applyModelChanges({
        model: { name: "Enzyme reaction", quantity_unit: "mmol" },
        compartments: [{ op: "create", name: "cell", size: 1 }],
        species: [
            { op: "create", name: "E", compartment: "cell", initial_concentration: 1 },
            { op: "create", name: "S", compartment: "cell", initial_concentration: 10 },
            { op: "create", name: "ES", compartment: "cell", initial_concentration: 0 },
            { op: "create", name: "P", compartment: "cell", initial_concentration: 0 },
        ],
        reactions: [
            { op: "create", name: "bind", scheme: "E + S = ES" },
            { op: "create", name: "cat", scheme: "ES -> E + P" },
        ],
    });

    console.log(copasi.getMoieties());
    // [
    //   { dependent_species: 'ES', total_amount: 1, total_number: 6.022e+20,
    //     unit: 'mmol', expression: 'ES + E' },
    //   { dependent_species: 'P', total_amount: 9, total_number: 5.420e+21,
    //     unit: 'mmol', expression: 'P - E + S' }
    // ]   (rounded)

Each entry names the dependent species, the total in the model's quantity
unit (``total_amount``) and in particles (``total_number``), and the
conservation relation. The first moiety is the total enzyme. The second is
the total substrate ``S + ES + P``, written with the independent species
only: ``ES`` is itself dependent (``ES = 1 - E``), so the relation becomes
``P - E + S`` and its total ``10 - 1 = 9``. Totals can therefore be negative.

The totals use the initial values, so they follow changes:

.. code-block:: javascript

    copasi.setValue("E", 2);
    console.log(copasi.getMoieties().map((m) => m.total_amount));
    // [ 2, 8 ]   (rounded)
