import { execFileSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

const root = path.resolve(process.argv[2] ?? "dist-npm");
const version = fs.readFileSync("VERSION.txt", "utf8").trim();

function fail(message) {
    console.error(message);
    process.exit(1);
}

function read(name) {
    const file = path.join(root, name);
    if (!fs.existsSync(file)) {
        fail(`missing ${name}`);
    }
    return fs.readFileSync(file, "utf8");
}

const glue = read("copasijs.js");
if (!/export default createCpsModule\s*;/.test(glue)) {
    fail("copasijs.js does not default-export createCpsModule");
}
// -O2 and above minify the glue: new URL("copasijs.wasm",import.meta.url)
if (!/new URL\(\s*(['"`])copasijs\.wasm\1\s*,\s*import\.meta\.url\s*\)/.test(glue)) {
    fail("copasijs.js does not locate copasijs.wasm with import.meta.url");
}

// the node glue (same wasm) must be a node build: it reads the wasm with fs
const nodeGlue = read("copasijs.node.js");
if (!/export default createCpsModule\s*;/.test(nodeGlue)) {
    fail("copasijs.node.js does not default-export createCpsModule");
}
if (!nodeGlue.includes("copasijs.wasm")) {
    fail("copasijs.node.js does not refer to copasijs.wasm");
}
if (nodeGlue === glue) {
    fail("copasijs.node.js is the web glue");
}

const wasm = path.join(root, "copasijs.wasm");
if (!fs.existsSync(wasm) || fs.statSync(wasm).size === 0) {
    fail("copasijs.wasm is missing");
}

const copasi = read("copasi.js");
if (!copasi.includes("export { COPASI };") || !copasi.includes("export default COPASI;")) {
    fail("copasi.js is missing ESM exports");
}
if (copasi.includes("module.exports")) {
    fail("copasi.js still assigns module.exports");
}

const pkg = JSON.parse(read("package.json"));
if (pkg.name !== "@copasi/copasijs") {
    fail(`package name is ${pkg.name}`);
}
if (pkg.version !== version) {
    fail(`package version ${pkg.version} does not match VERSION.txt ${version}`);
}
const listed = pkg.files ?? [];
const listedText = JSON.stringify(listed);
if (listedText.includes("test") || listedText.includes(".data")) {
    fail("package files list tests or a data file");
}
const entry = pkg.exports?.["."] ?? {};
const conditions = Object.keys(entry);
if (entry.node !== "./index.node.js" || conditions.indexOf("node") > conditions.indexOf("default")
    || conditions.indexOf("node") > conditions.indexOf("import") || conditions[0] !== "types") {
    fail(`package exports need types first, then node -> ./index.node.js before import/default: ${JSON.stringify(entry)}`);
}
for (const name of ["index.js", "index.node.js", "index.d.ts", "copasijs.js", "copasijs.node.js", "copasijs.wasm", "copasi.js", "copasi.d.ts", "README.md", "LICENSE"]) {
    if (!listed.includes(name)) {
        fail(`package files list is missing ${name}`);
    }
    if (!fs.existsSync(path.join(root, name))) {
        fail(`missing ${name}`);
    }
}

const dry = execFileSync("npm", ["pack", "--dry-run", "--json"], {
    cwd: root,
    encoding: "utf8",
});
const packed = JSON.parse(dry);
const names = (packed[0]?.files ?? []).map((file) => file.path);
for (const name of ["copasijs.wasm", "copasijs.js", "copasijs.node.js", "index.node.js", "copasi.js", "copasi.d.ts", "index.d.ts", "index.js", "README.md", "LICENSE", "package.json"]) {
    if (!names.includes(name)) {
        fail(`npm pack is missing ${name}`);
    }
}

console.log(`npm package shape ok (${pkg.name}@${pkg.version})`);

// Smoke test: install the packed tarball into an empty project and use it
// from Node through the package name, as a user (or a test runner) would.
const work = fs.mkdtempSync(path.join(os.tmpdir(), "copasijs-npm-"));
let smokeError = null;
try {
    const packOut = execFileSync("npm", ["pack", "--json", "--pack-destination", work], {
        cwd: root,
        encoding: "utf8",
    });
    const tarball = path.join(work, JSON.parse(packOut)[0].filename);
    const project = path.join(work, "project");
    fs.mkdirSync(project);
    fs.writeFileSync(path.join(project, "package.json"), JSON.stringify({ name: "smoke", private: true, type: "module" }));
    execFileSync("npm", ["install", "--no-audit", "--no-fund", "--ignore-scripts", tarball], {
        cwd: project,
        stdio: "inherit",
    });
    fs.copyFileSync(path.resolve("example_files/brusselator.cps"), path.join(project, "brusselator.cps"));
    fs.writeFileSync(path.join(project, "smoke.mjs"), `
import fs from "node:fs";
import createCpsModule, { COPASI, createCpsModule as named } from "@copasi/copasijs";
if (named !== createCpsModule) throw new Error("named and default createCpsModule differ");
const copasi = new COPASI(await createCpsModule());
const info = copasi.loadModel(fs.readFileSync("brusselator.cps", "utf8"));
if (info.status !== "success") throw new Error("loadModel: " + JSON.stringify(info));
const rows = copasi.simulateEx2D(0, 10, 11);
if (rows.length !== 11) throw new Error("simulateEx2D returned " + rows.length + " rows");
console.log("node smoke test ok: COPASI " + copasi.version + ", " + rows.length + " rows");
`);
    execFileSync(process.execPath, ["smoke.mjs"], { cwd: project, stdio: "inherit" });
} catch (e) {
    smokeError = e;
} finally {
    fs.rmSync(work, { recursive: true, force: true });
}
if (smokeError) {
    fail(`node smoke test failed: ${smokeError.message}`);
}
