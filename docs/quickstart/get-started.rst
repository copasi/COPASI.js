Quickstart
==========

.. _using_library:

Install from npm
----------------

.. code-block:: bash

    npm install @copasi/copasijs

The package is an ES module. The same import works in Node and with
bundlers such as Vite, webpack and Rollup:

.. code-block:: javascript

    import fs from "node:fs";
    import createCpsModule, { COPASI } from "@copasi/copasijs";

    const copasi = new COPASI(await createCpsModule());
    console.log(copasi.version);  // e.g. 4.48.309

    copasi.loadModel(fs.readFileSync("brusselator.cps", "utf8"));
    const rows = copasi.simulateEx2D(0, 10, 11);
    console.log(rows.length);     // 11

``createCpsModule`` loads the WebAssembly module and ``COPASI`` wraps it.
In Node the package resolves to a Node build of the module; bundlers that
build for the browser use the web build. Both load the same
``copasijs.wasm``. Use ``import``, not ``require``.

In a browser there is no file system: fetch the model and pass its text to
``loadModel``. :doc:`../examples/examples` continues from here.

Use with script tags
--------------------

Pages without a bundler load the files from the archives attached to each
`release <https://github.com/copasi/COPASI.js/releases>`_:

- ``copasijs-web.zip``: ``copasijs.js`` with ``copasijs.wasm``
- ``copasijs-web-single.zip``: ``copasijs.js`` with the WebAssembly embedded
- ``copasijs-node.zip``: the Node build, see `Use a local build`_

Both web archives contain the wrapper class ``copasi.js``. The scripts
define ``createCpsModule`` and ``COPASI``:

.. code-block:: html

    <script src="copasijs.js"></script>
    <script src="copasi.js"></script>
    <script>
      createCpsModule().then((module) => {
        const copasi = new COPASI(module);
        console.log(copasi.version);
      });
    </script>

Requirements
------------

The WebAssembly module uses native WebAssembly exception handling. It loads
in Chrome and Edge 95+, Firefox 100+, Safari 15.2+, and Node 18+. Older
runtimes cannot instantiate it.

.. _building_library:

Build from source
-----------------

The build needs the `Emscripten SDK <https://emscripten.org/docs/getting_started/downloads.html>`_,
CMake, Ninja and git. Activate the SDK, then run the scripts from the root
of the repository:

.. code-block:: bash

    source ~/emsdk/emsdk_env.sh
    ./dev/em-dependencies.sh

``em-dependencies.sh`` clones and builds the dependencies and COPASI into
``dev/em-dependencies``. It skips a part that is already installed, so it
runs once.

.. code-block:: bash

    ./dev/em-build.sh

``em-build.sh`` builds the library for Node into ``dist-node``. Settings
come from environment variables, for example ``ENVIRONMENT=web`` (into
``dist-web``), ``BUILD_TYPE=Debug`` or ``INSTALL_PREFIX``; the script lists
them all. Other scripts:

- ``./dev/em-test.sh`` builds ``dist-node`` and runs the tests.
- ``./dev/em-npm.sh`` builds the npm package into ``dist-npm``.

Use a local build
~~~~~~~~~~~~~~~~~

``dist-node`` holds the module (``copasijs.js``, ``copasijs.wasm``) and the
wrapper class (``copasi.js``) as CommonJS files:

.. code-block:: javascript

    const fs = require("fs");
    const createCpsModule = require("./copasijs.js");
    const COPASI = require("./copasi.js");

    createCpsModule().then((module) => {
        const copasi = new COPASI(module);
        copasi.loadModel(fs.readFileSync("brusselator.cps", "utf8"));
        console.log(copasi.simulateEx2D(0, 10, 11).length);  // 11
    });

For all build options see ``CMakeLists.txt``.
