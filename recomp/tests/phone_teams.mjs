// Plays two people on one seat; see phone_teams.sh. Usage: phone_teams.mjs OUT
import { check, hear, phone, picture, play, press, sees, silent, tell } from "./phone_pages.mjs";

await play("phone teams", async () => {
  // ---- a team of two ----
  const ana = await phone(), ben = await phone();
  await ana.fill("#typed", "Ana");
  await press(ana, "Player 1");
  await sees(ana, "The match is starting");    // the stand-in has no menus
  await ben.fill("#typed", "ana");
  await press(ben, "Team up with Ana");
  await sees(ben, "Someone else has this name");
  await ben.fill("#typed", "Ben");
  await picture(ben, "1-joining");
  await press(ben, "Team up with Ana");
  await sees(ben, "Team name");
  check(await ben.inputValue("#team") === "Ana", "the team begins with the first person's name");
  check(await ana.locator("#team").count() === 0, "the first person isn't interrupted");
  await ben.fill("#team", "Team Lucky");
  await picture(ben, "2-team");
  await press(ben, "Continue");
  tell("places");
  check(await hear("places") === "places Team Lucky/2 -/0 -/0 -/0", "the place has the team's name and two phones");
  // A third person finds no room, and can take another place.
  const cleo = await phone();
  check(await cleo.getByRole("button", { name: "Team Lucky" }).isDisabled(), "a team of two is full");
  await cleo.fill("#typed", "Cleo");
  await press(cleo, "Player 2");

  // ---- taking turns ----
  tell("match");
  await new Promise((done) => setTimeout(done, 400));    // the names are written a moment later, and long before the first turn
  tell("turn 0 0");
  check((await hear("line")) === "line 0 Team Lucky: Ana decides this turn", "the big screen says who decides");
  tell("name 0");
  check(await hear("name") === "name Team Lucky 2", "the game calls the player like the team");
  tell("ask 0 Buy this one?|Yes|No");
  await sees(ana, "Buy this one?");
  await sees(ben, "Ana decides. What would you do?");
  await sees(ben, "You decide next turn");
  await press(ben, "No");
  await sees(ana, "Ben suggests: No");
  await sees(ben, "Ana sees your suggestion");
  check(await silent("ok"), "a suggestion doesn't answer");
  await picture(ana, "3-decides");
  await picture(ben, "4-suggests");
  await press(ana, "Yes");
  check(await hear("ok") === "ok 0", "the one who decides answers");
  // Typing an amount, and suggesting one.
  tell("number 0 99");
  await sees(ben, "How many?");
  await ben.locator(".amount input").fill("42");
  await press(ben, "OK");
  await sees(ana, "Ben suggests: 42");
  await ana.locator(".amount input").fill("7");
  await press(ana, "OK");
  check(await hear("ok") === "ok 7", "the amount is the one of who decides");
  // Another player's turn changes nothing; the team's next one is Ben's.
  tell("turn 1 1");
  tell("ask 1 Sell?|Yes|No");
  await press(cleo, "Yes");
  check(await hear("ok") === "ok 0", "a player alone plays as before");
  tell("turn 2 0");
  check(await hear("line") === "line 0 Team Lucky: Ben decides this turn", "the turns go round");
  tell("ask 0 Roll it?|Yes|No");
  await sees(ana, "Ben decides. What would you do?");
  // Ben's phone goes away in the middle of the question: Ana decides, and Ben gets it back.
  await ben.context().setOffline(true);
  await ben.evaluate(() => socket.close());
  await sees(ana, "Roll it?");
  await ana.waitForFunction(() => document.getElementById("turn").textContent === "Your turn", null, { timeout: 4000 }).catch(() => check(false, "the other one stands in"));
  await ben.context().setOffline(false);
  await ben.waitForFunction(() => document.getElementById("turn").textContent === "Your turn", null, { timeout: 20000 }).catch(() => check(false, "and steps back"));
  await sees(ana, "Ben decides");
  await press(ben, "No");
  check(await hear("ok") === "ok 1", "the one who came back answers");

  // ---- the first tap counts ----
  await ana.getByRole("button", { name: /Your team/ }).click();
  await ana.getByRole("radio", { name: /First tap counts/ }).click();
  await sees(ana, "This counts from your team’s next turn");
  await press(ana, "Continue");
  tell("turn 3 0");
  tell("ask 0 Stop here?|Yes|No");
  await sees(ana, "The first tap counts");
  await sees(ben, "The first tap counts");
  await press(ben, "Yes");
  check(await hear("ok") === "ok 0", "the first tap answers");
  await sees(ben, "You answered for the team");
  await sees(ana, "Ben chose: Yes");
  await picture(ana, "5-first");
  // Two taps at once: the later one doesn't count, and that phone says so.
  tell("ask 0 Both at once?|Yes|No");
  await sees(ana, "Both at once?");
  await sees(ben, "Both at once?");
  for (const page of [ana, ben]) await page.evaluate(() => {
    window.said = [];
    new MutationObserver(() => said.push($("status").textContent)).observe($("status"), { childList: true });
  });
  await Promise.all([ana.evaluate(() => pick(0)), ben.evaluate(() => pick(1))]);
  const won = await hear("ok") === "ok 0" ? [ben, "Ana chose: Yes"] : [ana, "Ben chose: No"];
  await new Promise((done) => setTimeout(done, 300));
  const lines = await won[0].evaluate(() => said);
  check(lines.includes(won[1]) && !lines.includes("You answered for the team"), "the later tap isn't taken for the answer");

  // ---- captain and helper ----
  await ana.getByRole("button", { name: /Your team/ }).click();
  await ana.getByRole("radio", { name: /Captain and helper/ }).click();
  await picture(ana, "6-captain");
  await press(ana, "Make Ben captain");
  await sees(ana, "Ben is the captain.");
  await press(ana, "Continue");
  for (const turn of [4, 5]) {
    tell(`turn ${turn} 0`);
    tell(`ask 0 Invest ${turn}?|Yes|No`);
    await sees(ana, "Ben decides. What would you do?");
    await press(ben, "Yes");
    check(await hear("ok") === "ok 0", "the captain always decides");
  }
  check(await ben.textContent("#turn") === "Captain" && await ana.textContent("#turn") === "Helper", "both see what they are");

  // ---- what a phone that cheats can do ----
  tell("turn 6 0");
  tell("ask 0 Really?|Yes|No");
  await sees(ben, "Really?");
  await ana.evaluate(() => { for (const more of [{ t: "pick", id: state.ask.id, pick: 0 }, { t: "pick", id: state.ask.id, pick: 9 }, { t: "captain", person: 0 }, { t: "tap", k: "a" }, { t: "team", name: "Cleo", how: 77 }]) say(more); });
  check(await silent("ok"), "a helper can't answer, or become captain alone");
  await sees(ana, "Someone else has this name");
  tell("name 0");
  check(await hear("name") === "name Team Lucky 2", "a team can't take another player's name");

  // ---- the host removes the team ----
  tell("remove 0");
  await sees(ana, /This (phone|page) no longer plays/);
  await sees(ben, /This (phone|page) no longer plays/);
  tell("places");
  check((await hear("places")).startsWith("places -/0 Cleo/1"), "the place is free");
});
