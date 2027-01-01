# Inbox for problem reports

Players send problem reports from inside the game ([how that looks](../../recomp/docs/problem-reports.md)). They arrive here,
on a private page behind a password. Whoever runs the project reads them, and can turn one into a public GitHub issue.

It is a part of [the server program](../../recomp/docs/own-server.md) (not on Windows), and **off unless you start it**: `roomserver inbox`. A server for
matches never takes reports. The inbox is always a process of its own, so a flood of reports or a mistake in here can't hurt
matches, and the password and the GitHub key are nowhere near the part that players' matches go through.

- [`inbox.cpp`](inbox.cpp) decides who may do what, and has the sign-in and the limits.
- [`reports.cpp`](reports.cpp) keeps the reports, each in a file.
- [`text.cpp`](text.cpp) takes out of strangers' words what could do harm.
- [`github.cpp`](github.cpp) opens the public issue.
- [`public`](public) is the page. It is built into the program.

## Try it on your computer

    cmake -S libs/netplay -B build && cmake --build build --target roomserver
    node server/inbox/test.mjs build/roomserver            # Tries all of it, with a stand-in for GitHub
    node server/inbox/test.mjs build/roomserver FOLDER     # The same, and saves a picture of the page there (needs Playwright)

Nothing leaves the computer. To click through it yourself, with a password of 20 characters or more:
`PASSWORD=... build/roomserver inbox --site http://localhost:24519`, then <http://localhost:24519/inbox/>.

## Run it

The game sends reports only to the address in `recomp/runtime/src/fs_report_send.cpp`, whatever server a player chose. So an inbox of your own is
only of use with a game that you build yourself. `roomserver inbox` without options lists the options. It needs:

- a web server in front that adds the encryption, passes `/report` and `/inbox/` on, and adds the visitor's network address at the
  end of `X-Forwarded-For`. The inbox only listens to the computer it is on
- `--site`, its address as visitors see it, `--data`, the folder for the reports, and `--repository OWNER/NAME` for "Open public issue"
- `curl`, for GitHub and Discord, so that the system's updates look after encryption and certificates. The Docker image has none, so issues can't be opened from there

Secrets come from systemd's credentials, or else from the environment:

- `PASSWORD`, for the page: long and random. Without it, the inbox takes no reports. A new one ends every sign-in
- `GITHUB_TOKEN`, for "Open public issue": a [fine-grained token](https://github.com/settings/personal-access-tokens/new) for only that
  repository, with only "Issues: Read and write". The issues get the label `bug`. They appear under the name of the token's owner
- `DISCORD_WEBHOOK`, optional: the address of a webhook in a private channel. It gets a line when a report arrives, at most one in
  ten minutes, with a link to the page and nothing from the report

Players are told when reports are deleted, and that a copy in a backup of the server can last up to 4 weeks longer. So keep no backup of the folder
with the reports for longer than that. Only one inbox may use the folder at a time.

## What it keeps

For each report: what the player wrote, the version, the system, the graphics card, the packed log, and a scrambled
network address that changes each day. All of it is deleted after `--keep-days`, 30 without it, or sooner by hand. "Keep it longer" adds time, up to 90 days
after the report came. What is deleted is overwritten first, but stays in backups that were made before. Nothing logs requests, and the network address itself is only in memory, for about a minute.

If you change the 30 or the 90 days (`kLongestKept` in `inbox.cpp`), change what players are told too: `Agreement` in
`recomp/runtime/src/fs_report.cpp`, and `relay/public/privacy.html`.

When a player asks for a report to be deleted, they give its number, which the game showed them when it was sent. Find it on the page and
press "Delete". Without the number, go by the time and the words. Do the same, within days, when a parent asks or when a report shows that a child
under 13 wrote it. If it became public, delete the issue on GitHub too, which only the repository's owner can do.

## Before a report becomes public

Read it, and take out names and other personal details: the page lets you change the title and the text. If it hints at a child under 13, such as "I'm 11" or
a school class, delete it and never post it. Posting stays a person's step, so don't automate it.

## Against junk

Anybody can send something here, so:

- five reports a minute and ten a day from one network, 1.5 MB each, and 300 in the inbox at once. Past that the game says so,
  and still offers to save the file
- "Delete all from this sender" removes everything that came from the same network that day
- nothing is public before somebody presses the button. In the issue, mentions, links, pictures and HTML from a
  player do nothing
- the page shows players' words as plain text only, and unpacks at most 16 MB of a log
- the sign-in is only for `/inbox/`: browsers don't send it to the server for matches, which has the same address
