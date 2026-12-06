// SPDX-License-Identifier: GPL-3.0-only
// The installer as the page ships it: the update protocol inlined in build/play/MOPE-1.html, taken out
// of the page and run against a simulated FM-1 (tests/web/fake_fm1.mjs; after Felucca's
// web/test_web.mjs), and the real package read the way the page reads it.
//   node tests/web/updater_test.mjs        (after web/play/build.sh; uses build/mope.fwsc if there)
import { existsSync, readFileSync } from "node:fs";
import { FakeFM1 } from "./fake_fm1.mjs";

let failed = 0;
const ok = (cond, what) => { console.log(`${what.padEnd(70)} ${cond ? "ok" : "FAIL"}`); if (!cond) failed++; };

const page = readFileSync("build/play/MOPE-1.html", "utf8");
const a = page.indexOf("/* ---- the update protocol: web/fm1pkg.js, web/fm1ota.js ---- */"), b = page.indexOf("/* ---- end of the update protocol ---- */", a);
ok(a > 0 && b > a, "the page carries the inlined update protocol");
const lib = page.slice(a, b) + "\nexport { Updater, productOf, logicalImage };";
const { Updater, productOf, logicalImage } = await import("data:text/javascript;base64," + Buffer.from(lib).toString("base64"));

const image = Uint8Array.from({ length: 0x2000 }, (_, i) => (i * 7) & 0xFF);
const steps = [];
const dev = new FakeFM1(image, { after: "FM-1_6673000100" });
const got = await new Updater(dev.access).install(image, "FM-1_6673000100", (k) => steps.push(k));
ok(got === "FM-1_6673000100" && dev.bad === 0 && steps.includes("write") && steps.at(-1) === "done",
  `install: running firmware -> loader -> the new firmware (${dev.served} reads, all right)`);

const dev2 = new FakeFM1(image, { unplugAfter: 3 });
dev2.boot("ota-FM-1_900", "Felucca Update");
const t0 = Date.now();
ok(await new Updater(dev2.access).resume(image) === false && Date.now() - t0 < 6000, "unplugged during the write: stops at once");

const dev5 = new FakeFM1(image);
dev5.boot("ota-SMK-37 Elite_900", "Felucca Update");
const e5 = await new Updater(dev5.access).resume(image, () => {}, "FM-1_6673").then(() => null, (x) => x);
ok(e5 && e5.code === "model" && dev5.served === 0, "an SMK-37 in update mode, an FM-1 file: 'model', nothing written");
const dev6 = new FakeFM1(image, { after: "SMK-37 Elite_6673" });
dev6.boot("ota-SMK-37 Elite_900", "Felucca Update");
ok(await new Updater(dev6.access).resume(image, () => {}, "SMK-37 Elite_6673") === true, "an SMK-37 in update mode, its own file: written");

const dev3 = new FakeFM1(image, { unplugAfter: 2 });
const e = await new Updater(dev3.access).install(image, "FM-1_6673").then(() => null, (x) => x);
ok(e && e.code === "lost", "unplugged in step 1: 'lost', nothing written");
const e2 = await new Updater({ inputs: new Map(), outputs: new Map() }).install(image, "FM-1_6673").then(() => null, (x) => x);
ok(e2 && e2.code === "notfound", "no FM-1 connected: 'notfound'");
const dev4 = new FakeFM1(image, { after: "FM-1_015" });
const e3 = await new Updater(dev4.access).install(image, "FM-1_6673").then(() => null, (x) => x);
ok(e3 && e3.code === "mismatch" && e3.detail === "FM-1_015", "it comes back as something else: 'mismatch', with what it reports");

if (existsSync("build/mope.fwsc")) {
  const raw = new Uint8Array(readFileSync("build/mope.fwsc"));
  const img = logicalImage(raw);
  ok(/^FM-1_6673\d*$/.test(productOf(raw)) && img.length === raw.length - 20, `build/mope.fwsc: ${productOf(raw)}, its image ${img.length} B`);
} else {
  console.log(`${"build/mope.fwsc (no firmware build)".padEnd(70)} skip`);
}
console.log(failed ? `UPDATER TESTS FAILED (${failed})` : "updater tests passed");
process.exit(failed ? 1 : 0);
