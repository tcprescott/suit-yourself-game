// Runs the inbox on this computer with a stand-in for GitHub, and tries it from outside. Nothing leaves the computer.
//   node server/inbox/test.mjs ROOMSERVER [FOLDER]
// With a folder it also saves a picture of the page there, which needs Playwright.
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { randomBytes } from "node:crypto";
import { mkdirSync, mkdtempSync, openSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { gzipSync } from "node:zlib";

const program = process.argv[2];
const pictures = process.argv[3];
const work = mkdtempSync(join(tmpdir(), "inbox-"));
const port = Number(process.env.PORT ?? 8790);
const site = `http://127.0.0.1:${port}`;
const PASSWORD = "a password only for this test";

const asked = [];
let githubStatus = 201, githubPause = 0;
const github = createServer(async (request, response) => {
  let body = "";
  for await (const part of request) body += part;
  asked.push({ path: request.url, key: request.headers.authorization, ...JSON.parse(body) });
  await new Promise((done) => setTimeout(done, githubPause));
  response.writeHead(githubStatus, { "Content-Type": "application/json" });
  response.end(JSON.stringify({ html_url: `https://github.com/example/game/issues/${asked.length}` }));
});
await new Promise((done) => github.listen(0, "127.0.0.1", done));

// Without limits for each minute, because everything here comes from one address. The last test has them.
const data = join(work, "reports");
const start = ({ options = {}, ...environment }) => spawn(program, ["inbox", ...Object.entries({ port, site, data, repository: "example/game",
  "github-api": `http://127.0.0.1:${github.address().port}`, "per-minute": 100000, ...options }).flatMap(([name, value]) => [`--${name}`, String(value)])], {
  env: { PATH: process.env.PATH, PASSWORD, GITHUB_TOKEN: "github_pat_key", ...environment },
});
let output = "";
const started = [];
async function run(settings = {}) {
  const at = `http://127.0.0.1:${settings.options?.port ?? port}/inbox/`;
  const one = start(settings);
  started.push(one);
  for (const stream of [one.stdout, one.stderr]) stream.on("data", (text) => (output += text));
  for (let tries = 0; !(await fetch(at).then((page) => page.ok, () => false)); ++tries) {
    assert.ok(tries < 100 && one.exitCode === null, output);
    await new Promise((done) => setTimeout(done, 100));
  }
  return one;
}
const files = () => readdirSync(data).map((name) => join(data, name));
// Stops the inbox, changes the facts of the reports in their files, and starts it again.
let server;
async function change(does) {
  const ended = new Promise((done) => server.on("exit", done));
  server.kill("SIGTERM");
  assert.equal(await ended, 0);
  for (const file of files().filter((name) => name.endsWith(".report"))) {
    const all = readFileSync(file);
    const end = all.indexOf(10);
    const facts = JSON.parse(all.subarray(0, end));
    does(facts);
    writeFileSync(file, Buffer.concat([Buffer.from(JSON.stringify(facts)), all.subarray(end)]));
  }
  server = await run();
}

let cookie = "";
const call = (path, body, headers = {}) => fetch(`${site}/inbox/api/${path}`, {
  method: body === undefined ? "GET" : "POST", headers: { Cookie: cookie, Origin: site, "Content-Type": "application/json", ...headers },
  body: body === undefined ? undefined : JSON.stringify(body),
});
const report = (what, change = {}) => ({ id: randomBytes(16).toString("hex"), what, version: "0.1.9 (812)", system: "Windows", details: "Windows 11, GeForce RTX 3060", ...change });
// Each from an address of its own unless the test says otherwise.
let address = 0;
const send = (facts, { log = gzipSync("Log\nline\n"), from = `192.0.2.${++address}`, headers = {} } = {}) => fetch(`${site}/report`, {
  method: "POST", headers: { "X-Forwarded-For": `198.51.100.7, ${from}`, ...headers }, body: Buffer.concat([Buffer.from(typeof facts === "string" ? facts : JSON.stringify(facts)), Buffer.from("\n"), log]),
});
const reports = async () => (await (await call("reports")).json()).reports;

try {
  server = await run();

  // Nobody gets in without the password.
  const page = await fetch(`${site}/inbox/`);
  assert.match(page.headers.get("Content-Security-Policy"), /default-src 'self'/);
  assert.equal((await call("reports")).status, 401);
  assert.equal((await call("reports/ABCDEF/log")).status, 401);
  assert.equal((await call("reports/ABCDEF/delete", {})).status, 401);
  for (const password of ["", "wrong", `${PASSWORD} `, null, ["x"]]) assert.equal((await call("sign-in", { password })).status, 403);
  assert.equal((await call("sign-in", { password: PASSWORD }, { Origin: "https://example.com" })).status, 403);
  const signIn = await call("sign-in", { password: PASSWORD });
  assert.equal(signIn.status, 200);
  assert.match(signIn.headers.get("Set-Cookie"), /Path=\/inbox\/; .*Secure; HttpOnly; SameSite=Strict/);
  const good = signIn.headers.get("Set-Cookie").split(";")[0];
  cookie = good.replace(/=\d/, "=9");
  assert.equal((await call("reports")).status, 401, "a changed cookie");
  cookie = good;
  assert.deepEqual(await reports(), []);

  // A report arrives once, however often it is sent.
  const log = "Computer\nüñí\n".repeat(2000);
  const first = report("The dice don't stop\nIt happened twice.\r\nÄ 🎲");
  const sent = await send(first, { log: gzipSync(log) });
  assert.equal(sent.status, 201);
  const { number } = await sent.json();
  assert.match(number, /^[2-9A-Z]{6}$/);
  assert.equal((await (await send(first)).json()).number, number);
  let [one, ...others] = await reports();
  assert.equal(others.length, 0);
  assert.equal(one.what, "The dice don't stop\nIt happened twice.\nÄ 🎲");
  assert.equal(one.until - one.sent, 30 * 24 * 3600);
  assert.ok(!JSON.stringify(one).includes("192.0.2"));
  const packed = await call(`reports/${number}/log`);
  assert.equal(await new Response(packed.body.pipeThrough(new DecompressionStream("gzip"))).text(), log);

  // What isn't a report is refused.
  for (const facts of ["", "{", "null", "[]", "7", report("x", { id: "short" }), report("x", { id: 5 }), "x".repeat(30_000)]) assert.equal((await send(facts)).status, 400);
  assert.equal((await send(report("x"), { log: Buffer.from("not packed") })).status, 400);
  assert.equal((await send(report("x"), { log: Buffer.concat([gzipSync(""), randomBytes(1_600_000)]) })).status, 413);
  assert.equal((await send(report("x"), { headers: { Origin: "https://example.com" } })).status, 403);
  assert.equal((await fetch(`${site}/report`)).status, 404);
  assert.equal((await reports()).length, 1);
  // The largest that fits.
  assert.equal((await send(report("large"), { log: Buffer.concat([gzipSync(""), randomBytes(1_499_000)]) })).status, 201);
  // Wrong kinds of values become empty texts, and long ones are cut.
  const odd = await (await send(report(5, { version: { a: 1 }, system: "x".repeat(500), details: "a\u202eb\u0000c\nd" }))).json();
  const strange = (await reports()).find((r) => r.number === odd.number);
  assert.deepEqual([strange.what, strange.version, strange.system.length, strange.details], ["", "", 20, "abc d"]);

  // Ten a day from one network, which with IPv6 has many addresses.
  for (let i = 0; i < 10; ++i) assert.equal((await send(report(`junk ${i}`), { from: `2001:db8::${i + 1}` })).status, 201);
  assert.equal((await send(report("junk"), { from: "2001:0db8:0:0:ffff::1" })).status, 429);
  assert.equal((await send(report("other"), { from: "2001:db8:0:1::1" })).status, 201);
  const junk = (await reports()).find((r) => r.what === "junk 3");
  assert.equal((await call(`reports/${junk.number}/delete-sender`, {})).status, 200);
  assert.ok(!(await reports()).some((r) => r.what.startsWith("junk")));

  // Publishing: one issue, and the player's words can't do anything in it.
  const nasty = "@someone look at #12, GH-3 and example/game#4\n<img src=x onerror=1> <!-- hidden -->\n![p](https://evil.example/a.png) [safe](https://evil.example) www.evil.example `code` 0123456789abcdef0123456789abcdef01234567 \u202egnp";
  assert.equal((await call(`reports/${number}/publish`, { title: "t", text: "t" }, { Origin: "https://example.com" })).status, 403);
  assert.equal((await call(`reports/${number}/publish`, { title: " ", text: "t" })).status, 502);
  githubStatus = 401;
  assert.match((await (await call(`reports/${number}/publish`, { title: "t", text: "t" })).json()).problem, /key/);
  assert.equal((await reports()).find((r) => r.number === number).state, "new");
  githubStatus = 201;
  asked.length = 0;
  const both = await Promise.all([1, 2].map(() => call(`reports/${number}/publish`, { title: "Dice @someone", text: nasty })));
  assert.deepEqual(both.map((r) => r.status).sort(), [200, 409]);
  assert.equal(asked.length, 1);
  const [issue] = asked;
  assert.equal(issue.path, "/repos/example/game/issues");
  assert.equal(issue.key, "Bearer github_pat_key");
  assert.deepEqual(issue.labels, ["bug"]);
  assert.doesNotMatch(issue.title, /@\w/);
  assert.doesNotMatch(issue.body, /@\w|#\d|GH-\d|<|:\/\/|www\.|[^\\][[\]`]|[0-9a-f]{7,}|\u202e/);
  assert.match(issue.body, /\*\*Version:\*\* 0\.1\.9 \(812\)/);
  assert.ok(!issue.body.includes("üñí"), "the log stays private");
  assert.ok(!issue.body.includes(number), "the number is only for the sender");
  one = (await reports()).find((r) => r.number === number);
  assert.deepEqual([one.state, one.issue], ["public", "https://github.com/example/game/issues/1"]);

  // Close, open again, keep, delete, and the end of the time.
  const [late] = (await reports()).filter((r) => r.what === "other");
  const state = async () => (await reports()).find((r) => r.number === late.number)?.state;
  await call(`reports/${late.number}/close`, {});
  assert.equal(await state(), "closed");
  await call(`reports/${late.number}/reopen`, {});
  assert.equal(await state(), "new");
  await change((facts) => { if (facts.number === odd.number) facts.until = "1"; });
  await call(`reports/${late.number}/keep`, {});
  assert.equal(await state(), "new");
  assert.ok(!(await reports()).some((r) => r.number === odd.number));
  // Not for ever, however often the button is pressed.
  await change((facts) => { if (facts.number === late.number) facts.sent = String(facts.sent - 80 * 86400); });
  await call(`reports/${late.number}/keep`, {});
  await call(`reports/${late.number}/keep`, {});
  const kept = (await reports()).find((r) => r.number === late.number);
  assert.ok(Math.abs(kept.until - late.sent - 30 * 86400) < 120, "never shorter than it was");
  const soon = Math.floor(Date.now() / 1000) + 600;
  await change((facts) => { if (facts.number === late.number) facts.until = String(soon); });
  await call(`reports/${late.number}/keep`, {});
  assert.equal((await reports()).find((r) => r.number === late.number).until, late.sent + 10 * 86400);
  await call(`reports/${late.number}/delete`, {});
  assert.equal(await state(), undefined);
  for (const path of ["reports/ABCDEF/log", "reports/'/log", `reports/${number}/nothing`, "nothing"]) assert.equal((await call(path)).status, 404);

  // A full inbox refuses, and says so. What was never finished, or can't be read, doesn't stop it.
  for (let i = 0; i < 300; ++i)
    writeFileSync(join(data, `F${i}.report`), Buffer.concat([Buffer.from(`${JSON.stringify({ id: `f${i}`, number: `F${i}`, sent: "1", until: "9999999999", sender: "s", what: "full", state: "closed" })}\n`), gzipSync("")]));
  writeFileSync(join(data, "ABCDEF.new"), "half");
  await change(() => {});
  writeFileSync(join(data, "GGGGGG.report"), "{damaged");
  assert.ok(!files().some((name) => name.endsWith(".new")));
  assert.equal((await send(report("one more"))).status, 503);
  await call("reports/F7/delete-sender", {});
  await call(`reports/${(await reports()).find((r) => r.what === "large").number}/delete`, {});
  assert.equal(files().length, (await reports()).length + 1);
  rmSync(join(data, "GGGGGG.report"));

  // Nothing of a deleted report stays, and the rest is there after a restart.
  await send(report("Forgetmenot"));
  const [forget] = files().filter((name) => readFileSync(name).includes("Forgetmenot"));
  const open = openSync(forget, "r");
  await call(`reports/${(await reports()).find((r) => r.what === "Forgetmenot").number}/delete`, {});
  assert.ok(!files().includes(forget));
  const left = readFileSync(open);
  assert.ok(left.length > 0 && left.every((byte) => byte === 0));
  await change(() => {});
  assert.equal((await reports()).find((r) => r.number === number).state, "public");
  // It takes other requests while GitHub thinks, and so many at once.
  githubPause = 1500;
  const slow = (await reports()).find((r) => r.what === "" && r.state !== "public") ?? (await (async () => { await send(report("slow")); return (await reports()).find((r) => r.what === "slow"); })());
  const waiting = call(`reports/${slow.number}/publish`, { title: "Slow", text: "Slow" });
  const from = Date.now();
  const many = await Promise.all(Array.from({ length: 100 }, () => fetch(`${site}/inbox/`).then((r) => r.status)));
  assert.ok(many.every((status) => status === 200) && Date.now() - from < 1400, "waits for GitHub");
  assert.equal((await waiting).status, 200);

  // The limits for each minute, and no password.
  const strict = { options: { port: port + 1, data: `${data}2`, "per-minute": 5 } };
  await run(strict);
  const other = site.replace(port, port + 1);
  const attempt = () => fetch(`${other}/inbox/api/sign-in`, { method: "POST", headers: { Origin: site, "Content-Type": "application/json" }, body: '{"password":"x"}' });
  for (let i = 0; i < 5; ++i) assert.equal((await attempt()).status, 403);
  assert.equal((await attempt()).status, 429);
  // Secrets from files, as on the server. Here none is set yet.
  const secrets = join(work, "secrets");
  mkdirSync(secrets);
  for (const name of ["PASSWORD", "GITHUB_TOKEN", "DISCORD_WEBHOOK"]) writeFileSync(join(secrets, name), "");
  await run({ options: { port: port + 2, data: `${data}3` }, CREDENTIALS_DIRECTORY: secrets });
  assert.equal((await fetch(`${site.replace(port, port + 2)}/report`, { method: "POST", body: "x" })).status, 503);
  for (const path of ["/", "/inbox", "/inbox/../report", "//example.com/", "/inbox/inbox.js/x", "/inbox/api/", "/inbox/api/reports/"]) assert.ok((await fetch(`${site}${path}`)).status >= 400, path);

  if (pictures) {
    await send(report("Music stops after a stock sale\nI sold ten shares in district B, and the music stopped for the rest of the match. It came back in the menu."));
    await send(report("Can't see the promotion prompt\nThe text is cut off at the right when the window is small.", { system: "Mac", details: "macOS 26.2, Apple M3 Max" }));
    const { chromium } = (await import("node:module")).createRequire("/")("playwright");
    const browser = await chromium.launch();
    const view = await browser.newPage({ viewport: { width: 1100, height: 760 }, deviceScaleFactor: 2 });
    const errors = [];
    view.on("pageerror", (error) => errors.push(error.message));
    await view.goto(`${site}/inbox/`);
    await view.fill("#password", PASSWORD);
    await view.click("#sign-in button");
    await view.click("text=Music stops");
    await view.click("text=/^Show the log/");
    await view.waitForSelector("pre:not([hidden])");
    assert.equal(await view.textContent("pre"), "Log\nline\n");
    await view.click("text=Can't see the promotion");
    await view.screenshot({ path: join(pictures, "inbox.png") });
    await view.click("text=Open public issue");
    await view.waitForSelector("text=Public now");
    assert.deepEqual(errors, []);
    await browser.close();
  }
  assert.doesNotMatch(output, /rror|failed/, output);
  console.log("The inbox passed.");
} catch (error) {
  console.error(output.slice(-3000));
  throw error;
} finally {
  for (const one of started) one.kill("SIGKILL");
  github.close();
  rmSync(work, { recursive: true, force: true });
}
