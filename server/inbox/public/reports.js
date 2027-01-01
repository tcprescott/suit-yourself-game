// Problem reports from the game: read one, change its words, then open the public issue or delete it.
import { ask, button, day, make, say } from "./page.js";

const LONGEST_LOG = 16 << 20;
const states = { new: "Waiting", opening: "Being published", public: "Public", closed: "Closed" };

let main, answer, chosen;

export async function show(where) {
  main = where;
  answer = await (await ask("reports")).json();
  if (!answer.reports.some((one) => one.number === chosen)) chosen = (answer.reports.find((one) => one.state === "new") ?? answer.reports[0])?.number;
  draw();
}

function draw() {
  const report = answer.reports.find((one) => one.number === chosen);
  const list = make("ul", { className: "list" }, ...answer.reports.map((one) => {
    const item = make("button", { type: "button", on: { click: () => { chosen = one.number; say(""); draw(); } } },
      make("strong", {}, one.what.split("\n")[0].slice(0, 90) || "(no description)"),
      make("span", { className: "facts" }, make("span", { className: `state ${one.state}` }, states[one.state] ?? one.state), `, ${one.system}, ${day(one.sent)}`));
    if (one === report) item.setAttribute("aria-current", "true");
    return make("li", {}, item);
  }));
  main.replaceChildren(...(report ? [list, detail(report)] : [make("p", { className: "empty" }, "No reports. New ones from the game appear here.")]));
}

// Unpacks no more than LONGEST_LOG, however little space a prepared file takes.
async function readLog(number) {
  const reader = (await ask(`reports/${number}/log`)).body.pipeThrough(new DecompressionStream("gzip")).getReader();
  const text = new TextDecoder();
  let all = "", size = 0;
  for (;;) {
    const { value, done } = await reader.read().catch(() => { throw new Error("The file can't be unpacked."); });
    if (done) return all;
    all += text.decode(value, { stream: true });
    if ((size += value.length) > LONGEST_LOG) {
      reader.cancel();
      return `${all}\n(longer than any real report, so the rest is left out)\n`;
    }
  }
}

function detail(report) {
  const does = async (action) => {
    await ask(`reports/${report.number}/${action}`, {});
    await show(main);
  };
  const issueTitle = make("input", { id: "title", maxLength: 120, value: report.what.split("\n")[0].slice(0, 100) });
  const text = make("textarea", { id: "text", rows: 7, maxLength: 6000, value: report.what });
  const log = make("pre", { hidden: true, tabIndex: 0 });
  const open = report.state === "new" || report.state === "closed";

  const publish = button("Open public issue", async () => {
    const done = await (await ask(`reports/${report.number}/publish`, { title: issueTitle.value, text: text.value })).json();
    await show(main);
    say(`Public now: ${done.issue}`);
  }, "main");
  publish.disabled = !answer.canOpen;

  return make("article", {},
    make("h2", {}, `Report ${report.number}`),
    make("p", { className: "facts" }, `${report.version}, ${report.system}. ${report.details}`),
    make("p", { className: "facts" }, `Sent ${day(report.sent)}. Deleted with its log on ${day(report.until)}.`),
    report.issue.startsWith("https://github.com/") ? make("p", {}, make("a", { href: report.issue, rel: "noreferrer", target: "_blank" }, "Open the public issue")) : null,
    open ? make("section", { className: "issue" },
      make("h3", {}, "What becomes public"),
      make("label", { htmlFor: "title" }, "Title"), issueTitle,
      make("label", { htmlFor: "text" }, "Description"), text,
      make("p", { className: "facts" }, "Everyone can read this for good, so take out names and other personal details. If a child under 13 seems to have written it, delete the report instead."),
      make("p", { className: "facts" }, `The version, system and computer above are added. The log is not. The issue goes to ${answer.repository}.`),
      make("p", { className: "buttons" }, publish,
        report.state === "new" ? button("Close without an issue", () => does("close")) : button("Back to waiting", () => does("reopen"))),
      answer.canOpen ? null : make("p", { className: "facts" }, "Issues can be opened once the GitHub key is set.")) : null,
    report.state === "opening" ? make("p", {}, "This was interrupted. Look on GitHub whether the issue is there. ", button("Back to waiting", () => does("reopen"))) : null,
    make("section", {},
      make("h3", {}, "Private log"),
      make("p", { className: "buttons" },
        button(`Show the log (${Math.ceil(report.size / 1024)} KB packed)`, async () => {
          log.textContent = await readLog(report.number);
          log.hidden = false;
        }),
        button("Save it as a file", async () => {
          const file = URL.createObjectURL(new Blob([await readLog(report.number)], { type: "text/plain" }));
          make("a", { href: file, download: `report-${report.number}.txt` }).click();
          setTimeout(() => URL.revokeObjectURL(file), 10_000);
        })),
      log),
    make("p", { className: "buttons end" },
      report.until < report.sent + answer.longest ? button(`Keep it longer (until ${day(report.sent + answer.longest)} at most)`, () => does("keep")) : null,
      sure("Delete", "Delete it for good?", () => does("delete")),
      sure("Delete all from this sender", "Delete everything from them that day?", () => does("delete-sender"))));
}

// Asks on the button itself.
function sure(label, question, does) {
  let asked = false;
  const element = button(label, async () => {
    if (asked) return does();
    asked = true;
    element.textContent = question;
  }, "danger");
  return element;
}
