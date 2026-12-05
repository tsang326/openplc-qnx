// SPDX-License-Identifier: GPL-3.0-only
// Compile an IEC 61131-3 ST program with the STruC++ JS API and write the four
// files the OpenPLC runtime's Makefile.strucpp expects in core/generated/:
//   generated.cpp, generated.hpp, generated_debug.cpp (debugger + retain tables),
//   defines.h (PROGRAM_MD5), plus debug-map.json for clients.
// The STruC++ CLI does not emit the debug table; the OpenPLC editor does this
// through the same API. Usage: node st2cpp.mjs <strucpp-pkg-dir> <in.st> <outdir>
import { createHash } from "node:crypto";
import { cpSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { basename, join, resolve } from "node:path";
import { pathToFileURL } from "node:url";

const [pkgDir, inFile, outDir] = process.argv.slice(2);
if (!pkgDir || !inFile || !outDir) {
  console.error("usage: node st2cpp.mjs <strucpp-pkg-dir> <in.st> <outdir>");
  process.exit(2);
}
const api = await import(pathToFileURL(join(resolve(pkgDir), "dist/node/index.js")).href);

const source = readFileSync(inFile, "utf-8");
const md5 = createHash("md5").update(source).digest("hex");
const result = api.compile(source, {
  headerFileName: "generated.hpp",
  fileName: basename(inFile),
  libraries: api.discoverStlibs(join(resolve(pkgDir), "libs")),
  md5,
});

for (const w of result.warnings ?? []) console.warn("warning:", w.message ?? w);
if (!result.success) {
  for (const e of result.errors) console.error("error:", e.message ?? e);
  process.exit(1);
}
if (!result.debugTableCpp) {
  console.error("error: STruC++ returned no debug table");
  process.exit(1);
}
mkdirSync(outDir, { recursive: true });
writeFileSync(join(outDir, "generated.cpp"), result.cppCode);
writeFileSync(join(outDir, "generated.hpp"), result.headerCode);
writeFileSync(join(outDir, "generated_debug.cpp"), result.debugTableCpp);
writeFileSync(join(outDir, "defines.h"), `#define PROGRAM_MD5 "${md5}"\n`);
// the STruC++ runtime headers the generated code includes, from the same package
cpSync(join(resolve(pkgDir), "src/runtime/include"), join(outDir, "strucpp_runtime/include"), { recursive: true });
if (result.debugMap) writeFileSync(join(outDir, "debug-map.json"), JSON.stringify(result.debugMap, null, 2));
console.log(`ok: ${basename(inFile)} md5=${md5} -> ${outDir}`);
