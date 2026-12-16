Examples
========

Short examples of the JavaScript API, one task per page. Each page has a
snippet you can run as is; the comments show what it prints.

The snippets use the npm package ``@copasi/copasijs`` in Node. The package is
an ES module, so save a snippet as ``example.mjs`` (or use ``"type": "module"``
in your ``package.json``) and run it with ``node example.mjs``:

.. code-block:: bash

    npm install @copasi/copasijs
    node example.mjs

In a browser the calls are the same; only creating the module and reading
model files differ (see :doc:`load-model`).

The examples after :doc:`load-model` use a small linear pathway that is built
there in code, so they need no model file:

.. code-block:: text

    X0 = S1 = S2 -> X1        (X0 and X1 fixed, mass action kinetics)

.. toctree::
   :maxdepth: 1

   load-model
   time-course
   steady-state
   mca
   lna
   lyapunov
   moieties
   sensitivities
   efm
   scan
