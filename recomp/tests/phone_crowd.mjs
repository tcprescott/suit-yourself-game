// As many phones as a room takes, in the mod chaos_vote: one real page, and simple stand-ins for the others that all come from one network and
// answer at once. The room server has its usual limits. See phone_teams.sh. Usage: phone_crowd.mjs OUT --limits
import { check, code, hear, phone, picture, play, port, press, sees, tell } from "./phone_pages.mjs";

const ALL = 250, LATE = 2000;    // a page connects again when no answer comes for 4 seconds
const pause = (time) => new Promise((done) => setTimeout(done, time));
const until = async (done, wait = 20000) => { for (const end = Date.now() + wait; Date.now() < end; await pause(20)) if (done()) return true; return false; };

const bots = [];
let closed = 0, slowest = 0, heard = 0;
class Bot {
  constructor(i) {
    Object.assign(this, { i, seat: 0, ask: null, team: null, result: null, n: 0, sent: new Map() });
    this.socket = new WebSocket(`ws://127.0.0.1:${port}/v2/phone/${code}`);
    this.socket.onclose = () => closed++;
    this.socket.onmessage = ({ data }) => this.hear(JSON.parse(data), data.length);
  }
  say(message) { this.socket.send(JSON.stringify(message)); }
  send(message) { this.sent.set(++this.n, Date.now()); this.say({ ...message, n: this.n }); }
  hear(message, size) {
    heard += size;
    if (message.t === "seats" && !this.seat && !this.asked) this.asked = true, this.say({ t: "sit", seat: 1, key: `key-of-stand-in-${this.i}`.padEnd(32, "x"), name: `P${this.i}` });
    if (message.t === "seated") this.seat = message.seat;
    if (message.t === "team") this.team = message;
    if (message.t === "ask") this.ask = message, this.result = null;
    if (message.t === "votes") this.votes = message;
    if (message.t === "decided") this.result = message;
    if (message.t === "got") slowest = Math.max(slowest, Date.now() - this.sent.get(message.n)), this.sent.delete(message.n);
  }
}
const unanswered = () => bots.reduce((sum, bot) => sum + bot.sent.size, 0);

await play("phone crowd", async () => {
  tell("mod ../builtin/chaos_vote.luau");
  const page = await phone();
  await page.fill("#typed", "Ana");
  await press(page, "Join a team");
  await page.waitForFunction(() => state.seat > 0, null, { timeout: 4000 });
  const since = Date.now();
  while (bots.length < ALL - 1) {
    bots.push(new Bot(bots.length));
    if (bots.length === 4) await until(() => bots.every((bot) => bot.seat > 0)), check(new Set(bots.map((bot) => bot.seat)).size >= 2 && !bots.some((bot) => bot.seat > 3), "few people make few teams");
    if (bots.length % 10 === 0) await pause(10);
  }
  check(await until(() => bots.every((bot) => bot.seat > 0)), `everybody gets a team, not only ${bots.filter((bot) => bot.seat > 0).length}`);
  const joined = Date.now() - since;
  const seat = await page.evaluate(() => state.seat);
  const sizes = [1, 2, 3, 4].map((team) => bots.filter((bot) => bot.seat === team).length + (team === seat ? 1 : 0));
  check(Math.min(...sizes) >= 62 && Math.max(...sizes) <= 63, `the teams are even: ${sizes}`);
  const late = new WebSocket(`ws://127.0.0.1:${port}/v2/phone/${code}`);
  check(await new Promise((done) => { late.onclose = (event) => done(event.code); setTimeout(() => done(0), 3000); }) === 4004, "the room is full");
  await sees(page, `you and ${sizes[seat - 1] - 1} others`);
  await picture(page, "12-crowd-team");

  tell("match");
  await pause(400);
  // ---- everybody in a team votes at the same moment ----
  const team = bots.filter((bot) => bot.seat === seat);
  tell(`turn 0 ${seat - 1}`);
  tell(`ask ${seat - 1} Buy this one?|Yes|No`);
  check(await until(() => team.every((bot) => bot.ask)), "everybody in the team is asked");
  check(!bots.some((bot) => bot.seat !== seat && bot.ask), "nobody else is");
  const no = Math.floor(team.length * 0.6);
  team.forEach((bot, i) => bot.send({ t: "pick", id: bot.ask.id, pick: i < no ? 1 : 0, amount: 0 }));
  await sees(page, `${team.length} of ${team.length + 1} voted`);
  await picture(page, "13-crowd-vote");
  await press(page, "Yes");
  check(await hear("ok") === "ok 1", "most votes win");
  check(await until(() => team.every((bot) => bot.result?.pick === 1 && bot.result.votes === no)), "everybody hears the result");
  await sees(page, "Your team chose: No");

  // ---- all 249 tap as fast as in an arcade game ----
  const before = heard, start = Date.now();
  for (let i = 0; i < 20; i++) {
    for (const bot of bots) bot.send({ t: "tap", k: "a" });
    await pause(150);
  }
  check(await until(() => unanswered() === 0, 5000), `every tap is answered, not ${unanswered()} fewer`);
  const rate = Math.round((heard - before) / (Date.now() - start));
  check(slowest < LATE, `answers are quick, not ${slowest} ms`);
  check(closed === 0, `all stay connected, not ${closed} fewer`);
  console.log(`phone crowd: ${ALL} phones joined in ${joined} ms; slowest answer ${slowest} ms; ${rate} kB/s to all of them while they tap`);
});
