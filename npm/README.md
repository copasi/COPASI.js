# @copasi/copasijs

[COPASI.js](https://github.com/copasi/COPASI.js) as an ES module for Vite, webpack, Rollup, and Node.

```bash
npm install @copasi/copasijs
```

```javascript
import createCpsModule, { COPASI } from "@copasi/copasijs";

const module = await createCpsModule();
const copasi = new COPASI(module);
```

The same function is also a named export:

```javascript
import { createCpsModule, COPASI } from "@copasi/copasijs";
```

`copasijs.wasm` is published next to the generated glue. The glue loads it with `new URL("copasijs.wasm", import.meta.url)`. Pass `locateFile` only when a bundler does not rewrite that URL.

The same import works in Node, for example in scripts or test runners (vitest, jest, `node --test`). Node resolves the package to a Node build of the glue, `copasijs.node.js`, which reads the same `copasijs.wasm` from disk; bundlers building for the browser keep using the web glue. The package is ESM only: use `import`, not `require`.

```javascript
import fs from "node:fs";
import createCpsModule, { COPASI } from "@copasi/copasijs";

const copasi = new COPASI(await createCpsModule());
copasi.loadModel(fs.readFileSync("model.cps", "utf8"));
const rows = copasi.simulateEx2D(0, 10, 11);
```

Script-tag pages keep using the zip archives from the COPASI.js releases.

## Requirements

The WebAssembly module uses native WebAssembly exception handling. It loads in Chrome and Edge 95+, Firefox 100+, Safari 15.2+, and Node 18+. Older runtimes cannot instantiate it.
