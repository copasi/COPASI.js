Loading a model
===============

Create an instance
------------------

``createCpsModule`` loads the WebAssembly module; ``COPASI`` wraps it. One
instance holds one model at a time.

.. code-block:: javascript

    import createCpsModule, { COPASI } from "@copasi/copasijs";

    const copasi = new COPASI(await createCpsModule());
    console.log(copasi.version);  // e.g. 4.48.309

Load a model file
-----------------

``loadModel`` takes the content of a COPASI (``.cps``) or SBML file as a
string and returns information about the model. Check ``status``: on
``"error"``, ``messages`` says what went wrong.

.. code-block:: javascript

    import fs from "node:fs";
    import createCpsModule, { COPASI } from "@copasi/copasijs";

    const copasi = new COPASI(await createCpsModule());

    const info = copasi.loadModel(fs.readFileSync("brusselator.cps", "utf8"));
    if (info.status !== "success")
        throw new Error(info.messages);

    console.log(info.model.name);                       // The Brusselator
    console.log(info.species.map((s) => s.name));       // [ 'X', 'Y', 'A', 'B', 'D', 'E' ]
    console.log(info.reactions.map((r) => r.scheme));   // [ 'A -> X', '2 * X + Y -> 3 * X', ... ]

``brusselator.cps`` is in the ``example_files`` folder of the repository.

In a browser, fetch the file instead of reading it; the package import is
the same with a bundler such as Vite or webpack:

.. code-block:: javascript

    import createCpsModule, { COPASI } from "@copasi/copasijs";

    const copasi = new COPASI(await createCpsModule());
    const info = copasi.loadModel(await (await fetch("brusselator.cps")).text());

Build a model in code
---------------------

``newModel`` starts an empty model; ``applyModelChanges`` creates its
elements. This is the linear pathway the other examples use. Reactions get
mass action kinetics; their rate constants are the local parameters ``k1``
(forward) and ``k2`` (backward). The quantity unit ``#`` makes concentrations
particle numbers per litre.

.. code-block:: javascript

    import createCpsModule, { COPASI } from "@copasi/copasijs";

    const copasi = new COPASI(await createCpsModule());

    copasi.newModel();
    const info = copasi.applyModelChanges({
        model: { name: "Linear pathway", quantity_unit: "#" },
        compartments: [{ op: "create", name: "cell", size: 1 }],
        species: [
            { op: "create", name: "X0", compartment: "cell", initial_concentration: 100, type: "fixed" },
            { op: "create", name: "S1", compartment: "cell", initial_concentration: 0 },
            { op: "create", name: "S2", compartment: "cell", initial_concentration: 0 },
            { op: "create", name: "X1", compartment: "cell", initial_concentration: 0, type: "fixed" },
        ],
        reactions: [
            { op: "create", name: "v1", scheme: "X0 = S1", local_parameters: [{ name: "k1", value: 1 }, { name: "k2", value: 0.5 }] },
            { op: "create", name: "v2", scheme: "S1 = S2", local_parameters: [{ name: "k1", value: 2 }, { name: "k2", value: 1 }] },
            { op: "create", name: "v3", scheme: "S2 -> X1", local_parameters: [{ name: "k1", value: 3 }] },
        ],
    });

    console.log(info.status);                      // success
    console.log(copasi.floatingSpeciesNames);      // [ 'S1', 'S2' ]
    console.log(copasi.reactionNames);             // [ 'v1', 'v2', 'v3' ]

Read and change values
----------------------

``getValue`` and ``setValue`` take a name or a COPASI display name, such as
``(v1).k1`` for the local parameter ``k1`` of reaction ``v1``. For a species,
``setValue`` changes its initial concentration.

.. code-block:: javascript

    console.log(copasi.getValue("(v1).k1"));  // 1
    copasi.setValue("(v1).k1", 2);
    console.log(copasi.getValue("(v1).k1"));  // 2
    copasi.setValue("S1", 10);

``copasi.modelInfo`` returns the same information as ``loadModel``, for the
current state of the model.
