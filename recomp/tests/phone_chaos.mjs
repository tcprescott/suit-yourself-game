// Teams that vote on everything, with the mod chaos_vote; see phone_teams.sh. Usage: phone_chaos.mjs OUT
import { writeFileSync } from "node:fs";
import { resolve } from "node:path";
import { check, hear, phone, picture, play, press, sees, silent, tell } from "./phone_pages.mjs";

const pause = (time) => new Promise((done) => setTimeout(done, time));
const places = async () => { tell("places"); return hear("places"); };
// Two teams, so that one of them has three people. phone_crowd.mjs has the mod itself.
const two = resolve(process.argv[2], "two_teams.luau");
writeFileSync(two, "game.team_vote(2, 10)\n");

await play("phone chaos", async () => {
  tell(`mod ${two}`);
  const people = [];
  const enter = async (name) => {
    const page = await phone();
    await page.fill("#typed", name);
    await sees(page, "You get into a team by chance");
    if (name === "Ana") await picture(page, "9-chaos-join");
    await press(page, "Join a team");
    await page.waitForFunction(() => state.seat > 0, null, { timeout: 4000 }).catch(() => check(false, `${name} gets a team`));
    people.push({ name, page, seat: await page.evaluate(() => state.seat - 1) });
  };
  for (const name of ["Ana", "Ben", "Cleo", "Dan", "Eva"]) await enter(name);
  const teamOf = (seat) => people.filter((person) => person.seat === seat).map((person) => person.page);
  check(new Set(people.slice(0, 2).map((person) => person.seat)).size === 2, "the first two are in two teams");
  const [big, small] = teamOf(0).length === 3 ? [0, 1] : [1, 0];
  check(teamOf(big).length === 3 && teamOf(small).length === 2, "the teams are as even as can be");
  const names = `places Team 1/${teamOf(0).length} Team 2/${teamOf(1).length} -/0 -/0`;
  check(await places() === names, "the places have the teams' names");

  tell("match");
  await pause(400);
  // ---- a vote of three ----
  const [one, other, three] = teamOf(big);
  tell(`turn 0 ${big}`);
  tell(`ask ${big} Buy this one?|Yes|No`);
  await sees(one, "Your team votes");
  check(await silent("ok"), "the match waits for the first vote, however long");
  await press(one, "No");
  await sees(other, "1 of 3 voted");
  await press(one, "Yes");    // a change of mind
  await press(other, "No");
  await sees(three, "2 of 3 voted");
  await picture(three, "10-chaos-vote");
  check(await three.locator("[data-votes]").count() === 2, "the choices show their votes");
  check(await silent("ok"), "the others have time");
  await press(three, "No");
  check(await hear("ok") === "ok 1", "most votes win");
  await sees(one, "Your team chose: No");
  check(await one.evaluate(() => document.querySelectorAll("[data-votes='2']").length) === 1, "the last vote shows too");
  await picture(one, "11-chaos-result");

  // ---- one is enough where there is one choice, and not everybody has to vote ----
  tell(`ask ${big} Read this|OK`);
  await press(other, "OK");
  check(await hear("ok") === "ok 0", "nobody votes on a single button");
  tell(`ask ${big} Stop here?|Yes|No`);
  await sees(one, "Stop here?");
  const since = Date.now();
  await press(one, "No");
  check(await hear("ok", 13000) === "ok 1", "after the time the votes that are there count");
  const took = Date.now() - since;
  check(took > 9000 && took < 12000, `the time is 10 seconds, not ${took} ms`);

  // ---- an amount: the middle one ----
  tell(`number ${big} 99`);
  for (const [page, amount] of [[one, 99], [other, 5], [three, 8]]) {
    await sees(page, "How many?");
    await page.locator(".amount input").first().fill(String(amount));
    await press(page, "OK");
  }
  check(await hear("ok") === "ok 8", "the middle amount counts");

  // ---- a team can't end the match ----
  tell(`other ${big}`);
  await sees(one, "Out for lunch");
  for (const line of ["Quick save", "Quit", "Concede"]) check(await one.getByRole("button", { name: line, exact: true }).isDisabled(), `nobody can vote for "${line}"`);
  const all = [one, other, three];
  for (const page of all) await page.evaluate(() => { for (const pick of [1, 2, 3]) say({ t: "pick", id: state.ask.id, pick }); for (const k of ["down", "2", "a"]) say({ t: "tap", k }); });
  check(await silent("ok"), "also not if the page cheats");
  tell(`buttons ${big}`);
  check(await hear("buttons") === "buttons 0", "buttons don't go around the vote");
  await press(one, "Out for lunch");
  await sees(other, "1 of 3 voted");
  check(await silent("ok"), "a vote for a line that is off doesn't count as one");
  await press(other, "Out for lunch");
  await press(three, "Out for lunch");
  check(await hear("ok") === "ok 0", "the other lines work");
  tell(`turn 0 ${big}`);

  // ---- somebody goes in the middle of a vote, and somebody comes ----
  const [left, right] = teamOf(small);
  tell(`turn 1 ${small}`);
  tell(`ask ${small} Sell?|Yes|No`);
  await press(left, "Yes");
  await sees(right, "1 of 2 voted");
  await right.close();
  check(await hear("ok") === "ok 0", "nobody waits for a phone that is gone");
  tell(`turn 2 ${big}`);
  await enter("Finn");
  check((await hear("line")).endsWith(": Finn joins the team"), "the big screen says who comes");

  // ---- the mod goes off: the teams decide as teams do ----
  tell("mods off");
  await sees(other, "Take turns");
  tell(`turn 4 ${big}`);
  tell(`ask ${big} Roll it?|Yes|No`);
  await sees(other, "Roll it?");
  await pause(300);
  check(await other.getByText("Your team votes").count() === 0, "nobody votes");
  // ---- what a phone that cheats can do ----
  tell(`mod ${two}`);
  await sees(other, "Your team votes");
  await other.evaluate(() => { for (const more of [{ t: "pick", id: state.ask.id, pick: 9 }, { t: "pick", id: state.ask.id, pick: -1 }, { t: "team", how: 1 }]) say(more); for (let i = 0; i < 20; i++) say({ t: "pick", id: state.ask.id, pick: 1 }); });
  await sees(other, "1 of ");
  check(await silent("ok"), "one phone has one vote");
});
