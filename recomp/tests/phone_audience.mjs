// People without a place vote on what the example mod audience_gift asks; see phone_teams.sh. Usage: phone_audience.mjs OUT
import { check, hear, phone, picture, play, press, sees, silent, tell } from "./phone_pages.mjs";

const pause = (time) => new Promise((done) => setTimeout(done, time));
const cash = async () => { tell("cash"); return hear("cash"); };

await play("phone audience", async () => {
  const ana = await phone(), dana = await phone(), emil = await phone();
  await ana.fill("#typed", "Ana");
  await press(ana, "Player 1");
  await sees(ana, "The match is starting");
  tell("mod audience_gift.luau");
  tell("match");
  await pause(300);
  check(await dana.getByText("Question for the audience").count() === 0, "nothing is asked before the first turn");

  // ---- a vote ----
  tell("turn 0 0");
  check(await hear("line") === "line -1 Audience: What does everybody get?", "the big screen shows the question");
  await sees(dana, "What does everybody get?");
  await sees(emil, "What does everybody get?");
  check(await ana.getByText("What does everybody get?").count() === 0, "players aren't asked");
  check(await dana.textContent("#turn") === "Audience", "the phone says that it is the audience");
  await press(dana, "Nothing");
  await press(dana, "100G each");    // a change of mind
  await press(emil, "100G each");
  await sees(emil, "You can change your vote");
  await picture(dana, "7-vote");
  // Votes that can't be right, and a player who votes.
  await emil.evaluate(() => { for (const more of [{ t: "vote", id: state.poll.id, pick: 9 }, { t: "vote", id: 99, pick: 3 }, { t: "vote" }]) say(more); });
  await ana.evaluate(() => say({ t: "vote", id: 1, pick: 3 }));
  await pause(200);
  for (const turn of [1, 2, 3]) tell(`turn ${turn} ${turn}`);
  check(await silent("log"), "the vote lasts a round");
  check(await cash() === "cash 0 0 0 0", "nothing happens before");
  tell("turn 4 0");
  check(await hear("log") === "log audience 1 2 0 0 0", "two votes for the first choice");
  check(await hear("line") === "line -1 Audience: The choice is: 100G each", "the big screen shows the result");
  check(await cash() === "cash 100 100 100 100", "everybody gets the same");
  await sees(dana, "The audience chose: 100G each");
  await sees(dana, "With 2 votes");
  await picture(dana, "8-result");

  // ---- the next question, through a quick save ----
  await sees(dana, "What does everybody get?");    // once the result has been read
  await press(dana, "A venture card each");
  tell("save");
  tell("load");
  await pause(200);
  // A phone that loses its connection votes again by itself, and one that leaves has no vote.
  await dana.evaluate(() => socket.close());
  await press(emil, "Nothing");
  await pause(1500);
  await emil.close();
  await pause(300);
  tell("turn 8 0");
  check(await hear("log") === "log audience 2 0 1 0 0", "the question is in the quick save, and the phone that is back has its vote");
  for (const player of [0, 3]) {
    tell(`card ${player}`);
    const card = Number((await hear("card")).slice(5));
    check(card >= 1 && card <= 128, "everybody gets a card");
  }
  tell("card 0");
  check(await hear("card") === "card 0", "once");

  // ---- nobody votes, and an online match in which another PC counts ----
  tell("turn 12 0");
  check(await hear("log") === "log audience 3 0 0 0 0", "no votes");
  check(await silent("line -1 Audience: The choice"), "then the big screen shows no result");
  check(await cash() === "cash 100 100 100 100", "and the mod does nothing");
  tell("guest");
  await pause(200);
  check(await dana.getByText("What does everybody get?").count() === 0, "phones of other PCs aren't asked");
  tell("turn 16 0");
  check(await silent("log"), "the match waits for the host's count");
  tell("arrived 3 1 0 2");
  check(await hear("log") === "log audience 4 3 1 0 2", "and goes on with it");
  check(await hear("news") === "news Audience: The choice is: 100G each", "the players read it");
  check(await cash() === "cash 200 200 200 200", "with the same result");
  check(await silent("mods"), "the mod ran without a mistake");
});
