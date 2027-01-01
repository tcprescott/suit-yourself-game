// What the tests with real phone pages share: starts the room server and the stand-in for the game, and opens pages.
// See phone_teams.sh.
import { spawn } from "node:child_process";
import { createRequire } from "node:module";

const { chromium } = createRequire(import.meta.url)("playwright");
export const out = process.argv[2], port = 24600 + Math.floor(Math.random() * 300);
// A phone, or any other window: PHONE_PAGE=1280x800 tries the page as on a computer.
const [width, height] = (process.env.PHONE_PAGE ?? "390x780").split("x").map(Number), viewport = { width, height };
let failures = 0;
export const check = (good, what) => { if (!good) { failures++; console.log(`failed: ${what}`); } };

const server = spawn(`${out}/netplay/roomserver`, ["--port", port, "--bind", "127.0.0.1", ...(process.argv.includes("--limits") ? [] : ["--no-limits"]), "--quiet"], { stdio: "inherit" });
await new Promise((done) => setTimeout(done, 500));
const game = spawn(`${out}/phone_teams`, [`ws://127.0.0.1:${port}`], { stdio: ["pipe", "pipe", "inherit"] });
const said = [];
let rest = "";
game.stdout.on("data", (data) => { const lines = (rest + data).split("\n"); rest = lines.pop(); said.push(...lines); });
export const tell = (line) => game.stdin.write(line + "\n");
// The next line of the game that begins so; those before it are dropped.
export async function hear(start, wait = 4000) {
  for (const end = Date.now() + wait; Date.now() < end; await new Promise((done) => setTimeout(done, 20))) {
    const at = said.findIndex((line) => line.startsWith(start));
    if (at >= 0) return said.splice(0, at + 1).pop();
  }
  return `nothing that begins with "${start}"`;
}
export const silent = async (start) => (await hear(start, 700)).startsWith("nothing");

const browser = await chromium.launch();
export const code = (await hear("room ")).slice(5);
export async function phone() {
  const page = await (await browser.newContext({ viewport })).newPage();
  page.on("pageerror", (error) => check(false, `the page broke: ${error}`));
  await page.goto(`http://127.0.0.1:${port}/#${code}`);
  return page;
}
export const sees = async (page, text, what = text) => check(await page.getByText(text).first().waitFor({ timeout: 4000 }).then(() => true, () => false), `sees "${what}"`);
export const press = (page, name) => page.getByRole("button", { name, exact: true }).click({ timeout: 4000 }).catch(() => check(false, `can press "${name}"`));
export const picture = (page, name) => page.screenshot({ path: `${out}/${name}.png` });

// Plays the test, and ends with what came of it.
export async function play(name, test) {
  try {
    await test();
  } catch (error) {
    check(false, error);
  } finally {
    await browser.close();
    game.stdin.end();
    server.kill();
  }
  console.log(failures ? `${name}: ${failures} checks failed` : `${name}: all passed`);
  process.exit(failures ? 1 : 0);
}
