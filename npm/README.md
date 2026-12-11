# @copasi/copasijs

Browser build of [COPASI.js](https://github.com/copasi/COPASI.js) for Vite, webpack, and Rollup.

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

Script-tag pages and Node keep using the zip archives from the COPASI.js releases. This package is the web build for bundlers.

## Requirements

The WebAssembly module uses native WebAssembly exception handling. It loads in Chrome and Edge 95+, Firefox 100+, Safari 15.2+, and Node 18+. Older runtimes cannot instantiate it.
