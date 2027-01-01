# Privacy

What players are told about their data, and what a change has to do to keep that true. The aim is to follow the GDPR, the
European Union's privacy law, which can also apply to a service run from elsewhere. Nobody with legal training has checked this.

- **The policy** is `relay/public/privacy.html`, at `/privacy` on our server. It is the only copy, so link to it.
  The script that updates the server copies it there, so a change is only online after the next update.
- **The online agreement** has to be accepted before anything connects to our server. The setup window offers it on the first start
  (`installer/app/suit_yourself/agreement.py`). In the game, "Find a room", "Make a room", "Join with a code" and
  "Watch a match" ask for it whenever it isn't accepted.
  "With friends", which opens a room for phones by itself, asks only if there is no answer yet; after a no it goes on without phones.
- **To read it or take it back:** "Online agreement" in Play Online > Online settings, and Help > Online agreement in the menu bar. The Phones window has it too while it is off.
- `runtime/src/hle/fs_privacy.cpp` has the words, `FsPrivacy::Accepted()` and `Question()`. They say only what is true of that version.
  Raise `kAgreement`, and `NUMBER` in the setup window, when they say something new, and everyone is asked again.
- `Config.toml` keeps the answer: `agreement` under `[online]` is that number, or 0 for a no.
- **Another server** (`server` under `[online]`) isn't ours, so the game doesn't show our agreement or policy for it. It says that
  somebody else runs it, asks again, and keeps in `agreement_other` which server was accepted. The choice can change while the game runs. Whoever runs one has to replace
  `relay/public/privacy.html` with a policy of their own. The code's license, the GPL, has nothing to do with the agreement.
- **Age:** the agreement and the policy say that online play is for people of 13 and older. Nobody is asked how old they are.
  Don't write anywhere that ages are asked or checked. `agreement_wait` in an older `Config.toml` no longer does anything.
- **Only on the player's computer:** `finished-matches.txt` ([More records](statistics.md)) and `dice-of-last-match.txt` have the names of
  the players of each match. Neither is sent anywhere, nor put in a problem report.
- **Downloads** of boards and textures don't need the agreement: the player asks for them, and they come from other sites. Something
  that connects by itself, such as the daily [look for updates](updates.md), does.

Accepting is a choice to use the service. It isn't "consent" in the GDPR's sense: the policy relies on legitimate interest
(Article 6(1)(f)), because consent would need a parent for younger players, and could be taken back for data already used.

## When a change handles more data

This means anything new that is sent, stored, shown to others, or asked of another site.

1. Send and keep as little as will do, and give it an end date that a program enforces.
2. Say in the policy what it is, why, who gets it and how long it stays, in the same pull request. The page has to be online before
   the game that needs it.
3. If it goes further than people expect, such as recording what they write, give it a switch of its own that is off at first, with the notice right there.
   Everything else must work without it.
4. Make sure that somebody's data can be found and deleted when they ask, and write down how.
5. Keep the policy true about [the server](own-server.md): names, codes, titles and network addresses stay in its memory. Its log has only counts, and
   the web server in front logs neither requests nor errors, because those have names, codes and addresses in them.
6. The server has backups, made by DigitalOcean: weekly ones stay 4 weeks, daily ones 7 days, in the same data center. They have what is on the disk, never what is in memory. So
   whatever a program writes to that disk lives up to 4 weeks longer than its own end date, and the policy has to say so. Of players' data, only problem reports may be written there.
   A plan with a longer time needs a change of the policy first.

## Children: the United States law (COPPA)

It covers commercial services that are aimed at children under 13, or that know that a child uses them. Whether it covers a free project, and
whether this game counts as aimed at children, are questions for a lawyer. The FTC looks at who really plays, but also at things such as cartoon characters.
[The FTC](https://ftc.gov/tips-advice/business-center/guidance/complying-coppa-frequently-asked-questions) doesn't require a service for a general audience to ask for ages, so we don't. If this one counted as aimed at children, saying "13 and older" wouldn't be
enough. So we act as if the law could apply:

- **Network addresses** count as personal information. They are allowed without a parent's permission only if nothing else personal is collected and they
  serve just to run and protect the service, so never use them for anything else.
- **A name** counts when it is a full name or a way to contact somebody. It is short and may be anything, so don't ask for a real one.
- **Text people write**, such as a room's title or a bug report, can hold anything. Tell people to leave personal details out,
  and delete what comes through. Logs must not have names, addresses or folders with somebody's name in them.
- **When we learn that somebody is under 13:** collect nothing more, and delete everything of theirs, within days. Don't ask them for more. Whoever runs the server writes down the date and what was deleted, without the name.
- **Problem reports** don't need the agreement: pressing "Send", with the notice right there, is a choice of its own.
- **Recording names or moves** changes the answer. First come a purpose, an end date that a program enforces, the policy, and a new number for the
  agreement. A room may only be recorded when everyone in it, phones too, has accepted that number. Older games haven't.

## When somebody writes

Answer within a month. Problem reports are found by their number, or by when they were sent and what they say: see "What it keeps" in `server/inbox/README.md`.
The server keeps no names or network addresses, so otherwise there is usually nothing to look up: say so.
A request to delete can only be matched by when somebody played and the room's code, because there are no accounts. A room still open can be
closed, which deletes it. Don't ask for proof of identity, and delete the message when it is done.
A deleted report can stay in a backup for up to 4 weeks: say so. **After restoring the server from a backup,** delete all problem reports in it, because nothing records which
of them had been deleted since. Do that before the inbox takes new ones.
If data gets into the wrong hands, the authorities may have to be told within 72 hours.
