# COPASI.js
This project hosts a wrapper for the COPASI API used
primarily for running simulations and steady state analysis 
of SBML/COPASI models. 

Main use of this project is as JavaScript wrapper of the
simulation API. For that we use Emscripten. 

## Install from npm

```bash
npm install @copasi/copasijs
```

The package is an ES module. The same import works in Node and with bundlers such as Vite, webpack and Rollup:

```javascript
import fs from "node:fs";
import createCpsModule, { COPASI } from "@copasi/copasijs";

const copasi = new COPASI(await createCpsModule());
console.log('Using COPASI: ', copasi.version);

// load a model file and simulate it
copasi.loadModel(fs.readFileSync("brusselator.cps", "utf8"));
console.log(copasi.simulateEx(0, 10, 11));
```

In a browser, fetch the model and pass its text to `loadModel`.

## Saving a model

`saveModel` returns the model in its current state: by default the COPASI file as a string. With `{ type: "sbml" }` (optionally `level` and `version`, default 3 and 1) or `{ type: "sedml" }` it returns SBML or SED-ML, and with `{ type: "combine" }` a COMBINE archive as `Uint8Array`, which also holds the experiment data of a parameter estimation. `loadCombineArchive` accepts such bytes as well as a path:

```javascript
const archive = copasi.saveModel({ type: "combine" });
fs.writeFileSync("model.omex", archive);
copasi.loadCombineArchive(archive);
```

## Simulation results as a float matrix

By default, `simulate`, `simulateEx`, and `simulateYaml` return every recorded value inside the JSON object, under `columns`. For long time courses that conversion is the expensive part.

Pass `includeData` as `false` to skip those numbers. The JSON result still has `status`, `num_variables`, `recorded_steps`, and `titles`. Read the values from `simulationMatrix` instead:

```javascript
var result = copasi.simulateEx(0, 10, 11, false);
var matrix = copasi.simulationMatrix;

// matrix.rows  == result.recorded_steps
// matrix.cols  == result.num_variables
// matrix.data  is a Float64Array, row-major:
//   value at time step s, variable v  ->  matrix.data[s * matrix.cols + v]
// variable names are result.titles[v]

console.log(result.titles[1], matrix.data[1]);
```

`matrix.data` is a view of the WASM memory, filled once from the recorded time course. It stays valid until the next `simulate`, `simulateEx`, `simulateYaml`, or `oneStep`, and until any call that grows the WASM heap. Copy it with `matrix.data.slice()` when the numbers need to outlive that.

The same flag works on `simulate(includeData)` and `simulateYaml(options, includeData)`. Leaving it out, or passing `true`, keeps the original JSON `columns`.


## Download Release
Pages without a bundler can take the archives attached to each release on the [releases page](https://github.com/copasi/COPASI.js/releases):

* `copasijs-web.zip` for the web, `copasijs.js` with `copasijs.wasm`
* `copasijs-web-single.zip` for the web, with the WebAssembly embedded in `copasijs.js`
* `copasijs-node.zip` for use with Node (CommonJS)

Each contains the wrapper class `copasi.js`. In a page:

```html
<script src="copasijs.js"></script>
<script src="copasi.js"></script>
<script>
  createCpsModule().then((module) => {
    const copasi = new COPASI(module);
    console.log(copasi.version);
  });
</script>
```

### Requirements

The WebAssembly module uses native WebAssembly exception handling. It loads in Chrome and Edge 95+, Firefox 100+, Safari 15.2+, and Node 18+. Older runtimes cannot instantiate it.

## Emscripten build
The build needs the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html), CMake, Ninja and git. Activate the SDK, then run from the root of the repository:

```bash
./dev/em-dependencies.sh   # dependencies and COPASI into dev/em-dependencies (once)
./dev/em-build.sh          # the library for Node into dist-node
./dev/em-test.sh           # build dist-node and run the tests
./dev/em-npm.sh            # the npm package into dist-npm
```

`em-build.sh` takes its settings from environment variables, for example `ENVIRONMENT=web` (into `dist-web`) or `BUILD_TYPE=Debug`. For all CMake options see `CMakeLists.txt`.

## Dependencies
This project requires: 

* [COPASI](https://github.com/copasi/COPASI)
* [copasi-dependencies](https://github.com/copasi/copasi-dependencies)
* <https://github.com/nlohmann/json> and
* <https://github.com/catchorg/Catch2> (on standalone builds)



## Building the standalone library
The best way to set this up, is to just install the COPASI dependencies first into a dependency directory, then compile the COPASISE library, and install it also into that directory. The code below can be used to test the library standalone on any system: 

```bash
git clone https://github.com/copasi/copasi-dependencies
cmake -G Ninja -B build-dependencies -S copasi-dependencies \
  -DCMAKE_INSTALL_PREFIX=dependencies \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_UI_DEPS=OFF \
  -DBUILD_zlib=ON \
  -DBUILD_archive=OFF \
  -DBUILD_NativeJIT=OFF \
  -DBUILD_uuid=OFF \
  -DBUILD_clapack=ON
cmake --build build-dependencies --config=Release


git clone https://github.com/copasi/COPASI
cd COPASI && git checkout release/Version-4.49 && cd ..
cd COPASI && gitTools/UpdateCopasiVersion --force && cd ..

cp COPASI/copasi/lapack/f2c.h dependencies/include 
cp COPASI/copasi/lapack/blaswrap.h dependencies/include

cmake -G Ninja -B build-copasi -S COPASI \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_GUI=OFF \
  -DENABLE_JIT:BOOL=OFF \
  -DCOPASI_INSTALL_C_API=ON \
  -DCMAKE_INSTALL_PREFIX=dependencies \
  -DCOPASI_DEPENDENCY_DIR=dependencies \
  -DCMAKE_PREFIX_PATH=dependencies

cmake --build build-copasi --config=Release
cmake --install build-copasi --config=Release
```

### Testing
Once the dependencies are compiled as above and installed into `dependencies`, you can
run the standalone test runner like so: 

```bash
git clone https://github.com/copasi/COPASI.js.git
cmake -DCOPASIJS_DEPENDENCY_DIR=dependencies -S COPASI.js -B build-copasijs
cmake --build build-copasijs --config=Release
cd build-copasijs && ctest -V
```

### AI Assistance

Parts of this project were developed with the assistance of AI-based tools, including Microsoft Copilot, Claude and ChatGPT. AI-generated suggestions were reviewed, tested, and modified by the project maintainers before inclusion in the codebase and documentation. The maintainers remain responsible for the correctness, licensing, and quality of all contributed content.


### Acknowledgements
This project has been possible thanks to [LiBiS](https://libis.bioquant.uni-heidelberg.de), the Baden-Württemberg Institute for Bioinformatics Infrastructure:

![LiBiS Logo](./docs/_static/libis-logo.svg)


and to the BMBF funded [de.NBI](https://www.denbi.de) initiative (031L0104A, W-de.NBI-016)):

![de.NBI logo](./docs/_static/deNBI_logo.jpg)


### License

This project is released under the [two clause BSD license](./LICENSE).
