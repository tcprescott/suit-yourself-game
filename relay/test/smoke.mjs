// Checks a relay that is online: smoke.mjs https://ADDRESS, or the file that wrangler wrote about a deployment.
import { readFileSync } from "node:fs";

const from = process.argv[2];
const address = /^https?:/.test(from) ? from : readFileSync(from, "utf8").trim().split("\n").map((line) => JSON.parse(line))
  .find((entry) => entry.type === "deploy").targets.find((target) => target.startsWith("https://"));

function closingCode(origin) {
  return new Promise((resolve, reject) => {
    const socket = new WebSocket(`${address.replace(/^http/, "ws")}/v2/phone/222222`, { headers: { Origin: origin } });
    socket.onclose = (event) => resolve(event.code);
    socket.onerror = () => resolve(1006);  // Some versions of Node don't close after a refusal.
    setTimeout(() => reject(new Error("no answer from the relay")), 10_000).unref();
  });
}

async function check() {
  const page = await fetch(address, { signal: AbortSignal.timeout(10_000) });
  if (!page.ok || !(await page.text()).includes("<title>Suit Yourself")) throw new Error(`the page answered ${page.status}`);
  if (!page.headers.get("Content-Security-Policy")) throw new Error("the page has no security headers");
  const policy = await fetch(new URL("/privacy", address), { signal: AbortSignal.timeout(10_000) });
  if (!policy.ok || !(await policy.text()).includes("<title>Privacy policy")) throw new Error(`the privacy policy answered ${policy.status}`);
  // 4003: no such room, so the relay looked for it.
  const own = await closingCode(address), other = await closingCode("https://example.com");
  if (own !== 4003) throw new Error(`a phone with a wrong code got ${own}`);
  const list = await new Promise((resolve, reject) => {
    const socket = new WebSocket(`${address.replace(/^http/, "ws")}/v2/rooms`, { headers: { "X-Game-Build": "1" } });
    socket.binaryType = "arraybuffer";
    socket.onmessage = (event) => { resolve(new Uint8Array(event.data)[0]); socket.close(); };
    socket.onclose = (event) => reject(new Error(`the room list closed with ${event.code}`));
    setTimeout(() => reject(new Error("no answer from the room list")), 10_000).unref();
  });
  if (list !== 43) throw new Error(`the room list began with ${list}`);
  if (other !== 1006) throw new Error(`another website got ${other}`);
}

// A new address can take a little while to work.
for (let tries = 1; ; ++tries) {
  try {
    await check();
    console.log("The page and the relay both answer.");
    break;
  } catch (error) {
    if (tries === 12) throw error;
    await new Promise((resolve) => setTimeout(resolve, tries === 1 ? 1000 : 5000));
  }
}
