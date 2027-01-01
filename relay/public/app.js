// The phone's side of party mode. The game says what this player owns and what it asks; this page shows it and sends
// back which choice was tapped. Messages: recomp/docs/party-mode.md. Everything from outside is put in as text.
"use strict";

const $ = (id) => document.getElementById(id);
const state = { code: "", seats: [], seat: 0, me: null, ask: null, sent: false, buttons: false, back: 0, choosing: false, over: false, loading: false, setup: null, picking: "", name: "", naming: "", problem: "", ended: false, away: false, custom: [], adding: false, resuming: false, clock: null, team: null, teaming: false, how: 0, joined: false, poll: null, vote: null, chosen: null, audience: false, random: false, mine: null, votes: null, other: "" };
let socket = null, tries = 0, timer = 0, droppedAt = 0;

// ---- small helpers ----

function make(tag, options = {}, ...children) {
  const { on, ...rest } = options, element = document.createElement(tag);
  for (const [name, value] of Object.entries(rest)) name in element && name !== "list" ? (element[name] = value) : element.setAttribute(name, value);
  if (on) element.addEventListener("click", on);
  element.append(...children.filter((child) => child !== null && child !== undefined && child !== ""));
  return element;
}
function drawing(paths, size) {
  const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("width", size);
  svg.setAttribute("height", size);
  svg.setAttribute("aria-hidden", "true");
  for (const [tag, attributes] of paths) {
    const shape = document.createElementNS("http://www.w3.org/2000/svg", tag);
    for (const [name, value] of Object.entries(attributes)) shape.setAttribute(name, value);
    svg.append(shape);
  }
  return svg;
}
const arrow = (d) => drawing([["path", { d, fill: "none", stroke: "currentColor", "stroke-width": 3.4, "stroke-linecap": "round", "stroke-linejoin": "round" }]], 34);
const die = () => drawing([["rect", { x: 1.2, y: 1.2, width: 21.6, height: 21.6, rx: 5, fill: "#fff", stroke: "#17233f", "stroke-width": 1.4 }],
  ...[[7, 7], [17, 7], [7, 17], [17, 17]].map(([cx, cy]) => ["circle", { cx, cy, r: 2.3, fill: "#17233f" }])], 42);
// Someone can also play in the browser of a computer.
const computer = matchMedia("(hover: hover) and (pointer: fine)").matches;
const number = (value) => Number(value).toLocaleString("en-US");
const button = (label, on, kind = "", options = {}) => make("button", { type: "button", className: "b " + kind, on, ...options }, label);

const stored = (name, value) => {
  try {
    if (value !== undefined) localStorage.setItem(name, value);
    return localStorage.getItem(name) || "";
  } catch { return ""; }   // private browsing
};
state.name = stored("name");
// A secret by which the game knows this phone again. Each room gets another one, so that nobody who had one room can
// take this phone's place in the next. Only a game that had to open a new room is told the old one.
let key = stored("key");
function newKey() {
  if (/^[0-9a-f]{32}$/.test(key) && (state.back || stored("room") === state.code)) return;
  key = Array.from(crypto.getRandomValues(new Uint8Array(16)), (byte) => byte.toString(16).padStart(2, "0")).join("");
  stored("key", key);
}

// ---- the sound for "your turn" ----

// Two soft notes of our own. A phone only lets a page make a sound after a tap, so any tap on the page opens the way:
// the one that takes a seat comes before the first turn.
let audio = null, quiet = stored("quiet") === "1", rang = -Infinity;
function openSound() {
  const Audio = window.AudioContext || window.webkitAudioContext;
  if (quiet || !Audio) return;
  audio ||= new Audio();
  if (audio.state !== "running") audio.resume().catch(() => {});   // iPhones stop it when the page was in the background
}
document.addEventListener("click", openSound, true);

function ring() {
  const now = performance.now();
  if (now - rang < 5000) return;   // the turn and its first question arrive one after the other
  rang = now;
  navigator.vibrate?.(60);
  if (quiet || audio?.state !== "running") return;
  for (const [after, pitch] of [[0, 659.26], [0.14, 987.77]]) {
    const start = audio.currentTime + after, note = audio.createOscillator(), loud = audio.createGain();
    note.type = "triangle";
    note.frequency.value = pitch;
    loud.gain.setValueAtTime(0, start);
    loud.gain.linearRampToValueAtTime(0.35, start + 0.01);
    loud.gain.exponentialRampToValueAtTime(0.001, start + 0.6);
    note.connect(loud).connect(audio.destination);
    note.start(start);
    note.stop(start + 0.65);
  }
}

const horn = () => drawing([["path", { d: "M3.5 9.5v5h4l5 4v-13l-5 4z", fill: "currentColor", stroke: "currentColor", "stroke-width": 1.6, "stroke-linejoin": "round" }],
  ["path", { d: quiet ? "M16 9.5l5 5M21 9.5l-5 5" : "M16 9c1.6 1.8 1.6 4.2 0 6M18.6 6.6c3 3.2 3 7.6 0 10.8", fill: "none", stroke: "currentColor", "stroke-width": 2, "stroke-linecap": "round" }]], 26);
function showSound() {
  $("sound").replaceChildren(horn());
  $("sound").setAttribute("aria-label", quiet ? "Turn the sound on" : "Turn the sound off");
}
$("sound").addEventListener("click", () => {
  quiet = !quiet;
  stored("quiet", quiet ? "1" : "");
  showSound();
  if (quiet) return;
  // Let the player hear what was turned on.
  openSound();
  audio?.resume().then(() => { rang = -Infinity; ring(); }, () => {});
});

// ---- pictures ----

// The game reads its own small pictures from the player's disc and sends them to the phones in its room. They come as
// plain pixels and are kept only as long as this page is open. Without them the page shows its own drawings, or nothing.
const pictures = new Map();
let allPictures = false;

function keep({ name, w, h, d }) {
  if (name === undefined) { allPictures = true; return draw("me"); }
  if (typeof name !== "string" || !/^[a-z]{1,6}\d{0,2}$/.test(name) || pictures.size > 100 || !(w > 0 && w <= 64 && h > 0 && h <= 64 && w % 1 === 0 && h % 1 === 0) || typeof d !== "string") return;
  let bytes;
  try { bytes = atob(d); } catch { return; }
  if (bytes.length !== w * h * 2) return;
  const image = new ImageData(w, h);
  for (let i = 0; i < w * h; i++) {
    const c = bytes.charCodeAt(i * 2) << 8 | bytes.charCodeAt(i * 2 + 1);    // the Wii's RGB5A3
    image.data.set(c & 0x8000 ? [(c >> 10 & 31) * 255 / 31, (c >> 5 & 31) * 255 / 31, (c & 31) * 255 / 31, 255]
      : [(c >> 8 & 15) * 17, (c >> 4 & 15) * 17, (c & 15) * 17, (c >> 12 & 7) * 255 / 7], i * 4);
  }
  pictures.set(name, image);
  for (const place of document.querySelectorAll(`[data-art="${name}"]`)) place.replaceWith(picture(name));
}

// The picture with this name, or `otherwise` until it is there.
function picture(name, otherwise = null) {
  const image = pictures.get(name);
  if (!name || !image) {
    const place = make("span", {}, otherwise);
    place.dataset.art = name || "";
    if (!otherwise) place.hidden = true;
    return place;
  }
  const canvas = make("canvas", { width: image.width, height: image.height, className: image.width === image.height ? "art square" : "art" });
  canvas.setAttribute("aria-hidden", "true");
  canvas.getContext("2d").putImageData(image, 0, 0);
  return canvas;
}
const face = (character) => (character >= 0 ? picture(`f${character}`) : null);

// ---- names ----

// The letters every font of the game has. The game checks again (libs/party/src/name.cpp): keep the two alike.
const LETTERS = "A-Za-z0-9ÀÁÂÄÆ-ÏÑ-ÖÙ-Üßàáâäæ-ïñ-öù-üŒœ";
const MOST_LETTERS = 10;
const tidy = (name) => name.normalize("NFC").replace(/[‘’]/g, "'").replace(/\s+/g, " ").trim();

// What is wrong with a name, or "". No name at all is fine: the game then uses the character's.
function wrongWith(name) {
  const strange = [...new Set(Array.from(name).filter((letter) => !new RegExp(`[${LETTERS} .,'!?&+#-]`, "u").test(letter)))];
  if (strange.length) {
    const seen = strange.filter((letter) => /[\p{L}\p{N}\p{P}\p{S}]/u.test(letter)).slice(0, 3).join(" ");
    return `The game can’t show ${seen || "some of these characters"}. Use letters, numbers and . , - ' ! ? & + #`;
  }
  if (name.length > MOST_LETTERS) return `Names have at most ${MOST_LETTERS} letters.`;
  return name && !new RegExp(`[${LETTERS}]`, "u").test(name) ? "A name needs a letter or a number." : "";
}

function sit(seat, team = false) {
  const typed = $("typed");
  state.name = tidy(typed ? typed.value : state.name);
  state.naming = wrongWith(state.name);
  if (state.naming) return draw();
  stored("name", state.name);
  state.joined = team;
  say({ t: "sit", seat, key, name: state.name, art: allPictures ? 1 : 0, ...(team ? { team: 1 } : {}) });
  pressed?.classList.add("sent");
}

// ---- the connection ----

// Our own server. Whoever runs another one has their own rules.
const OURS = "online.suit-yourself.synack.live";

const say = (message) => { if (socket?.readyState === WebSocket.OPEN) socket.send(JSON.stringify(message)); };

// What the game must answer at once. Without an answer the page says so, and then connects again: a phone that loses its
// network often doesn't notice. The game asks its question again then.
let asked = 0, answered = 0, slow = 0, lost = 0;
function send(message) {
  say({ ...message, n: ++asked });
  clearTimeout(slow);
  clearTimeout(lost);
  slow = setTimeout(() => { status("The game hasn’t answered yet"); }, 1500);
  lost = setTimeout(() => { if (socket && !state.ended) { const old = socket; old.close(); old.onclose({ code: 1006 }); } }, 4000);
}
function got(n) {
  answered = n;
  if (n !== asked) return;
  clearTimeout(slow);
  clearTimeout(lost);
  status(state.other ? state.other : state.sent ? state.ask?.first ? "You answered for the team" : "The game has your choice" : state.ask?.by !== undefined && state.suggested ? `${called(state.ask.by)} sees your suggestion` : "");
}
function status(text) {
  $("status").textContent = text;
  $("status").hidden = !text;
}
// Also while others play, so that this phone doesn't show an old state for long.
setInterval(() => { if (state.seat && document.visibilityState === "visible" && asked === answered && !state.away) send({ t: "here" }); }, 15000);

const ENDINGS = { 3: "There is no game with this code. Check the big screen.", 4: "This game has no room for another phone.", 11: "The game ended." };
const AWAY = 13;   // the computer lost its connection, and the server keeps the room for it

function connect() {
  clearTimeout(timer);
  const mine = new WebSocket(`${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/v2/phone/${state.code}`);
  socket = mine;
  // A phone can lose its own connection while it waits, without noticing.
  if (state.away) timer = setTimeout(() => { mine.close(); connect(); }, 60000);
  mine.onmessage = ({ data }) => {
    tries = 0;
    if (state.away) clearTimeout(timer);
    state.away = false;
    let message;
    try { message = JSON.parse(data); } catch { return; }
    heard(message);
  };
  mine.onclose = ({ code }) => {
    if (socket !== mine) return;
    socket = null;
    clearTimeout(slow);
    clearTimeout(lost);
    answered = asked;
    state.sent = state.starting = false;
    status("");
    const why = code >= 4000 ? code - 4000 : 0;
    if (state.ended) return;
    // The server lets this phone wait for the computer, and the game then asks who is there. That can take minutes.
    if (why === AWAY) {
      state.problem = "The computer lost its connection. The match goes on as soon as it is back.";
      state.ask = null;
      state.away = true;
      tries = 0;
      timer = setTimeout(connect, 500);
      return draw();
    }
    // The room is gone, but the game still knows this phone when it opens a new one.
    if (why === 0) droppedAt = Date.now();
    if (state.seat !== 0 && why === 3 && Date.now() - droppedAt < 60000) {
      // The server has started again, and the game opens the same room there in a moment.
      state.problem = "Connection lost. Trying again.";
      state.ask = null;
      timer = setTimeout(connect, 8000);
      return draw();
    }
    if (state.seat !== 0 && (why === 3 || why === 11)) {
      state.back = state.seat;
      state.seat = 0;
      state.ask = state.me = state.setup = null;
      state.problem = "This room is closed. If the big screen shows a new code, type that one.";
      state.code = "";
      state.away = false;
      return draw();
    }
    if (state.seat === 0 && (why || tries > 2)) {
      state.problem = state.resuming && why === 3 ? "" : ENDINGS[why] || "Can’t reach the game. Check the code and try again.";
      state.resuming = false;
      state.code = "";
      return draw();
    }
    state.problem = "Connection lost. Trying again.";
    state.ask = null;
    draw();
    timer = setTimeout(connect, Math.min(300 * 2 ** tries++, 15000));
  };
}

function heard(message) {
  if (message.t === "art") return keep(message);
  if (message.t === "got") return got(message.n);
  const before = state.ask;
  state.problem = "";
  switch (message.t) {
    case "seats":
      state.seats = message.seats;
      state.shut = !!message.shut;
      state.random = !!message.vote;    // the game puts everyone in a team
      // Back after a break: the game knows this phone by its secret.
      if (state.seat !== 0 || state.back || stored("room") === state.code) say({ t: "sit", seat: state.seat || state.back || Number(stored("seat")) || 1, key, name: state.name, art: allPictures ? 1 : 0 });
      state.seat = 0;
      break;
    case "name":
      if (state.seat) state.teaming = true;
      state.naming = message.problem === "taken" ? "Someone else has this name. Choose another one." : "The game can’t show this name. Choose another one.";
      break;
    case "poll":       // a mod asks the people who don't play
      state.poll = message.text === undefined ? null : message;
      state.audience = true;
      if (message.chosen !== undefined) {    // stays for a while, also above the next question
        state.chosen = message;
        clearTimeout(shown);
        shown = setTimeout(() => { state.chosen = null; draw("poll"); }, 12000);
      }
      if (state.poll && state.vote?.id === message.id && state.vote.code === state.code) say({ t: "vote", id: message.id, pick: state.vote.pick });    // this phone was away
      break;
    case "seated":
      status("");    // of the connection before
      state.naming = "";
      state.poll = state.chosen = null;
      state.audience = false;
      state.seat = message.seat;
      state.back = 0;
      if (state.joined) openTeam();    // the second person is asked how the team decides
      state.joined = false;
      stored("room", state.code);
      stored("seat", String(message.seat));
      stayAwake();
      break;
    case "me": {
      const mine = !!state.me?.mine;
      state.me = message.name === undefined ? null : message;
      if (!message.lunch) state.returning = false;
      state.choosing = !!message.choosing;
      state.over = !!message.over;
      state.loading = !!message.loading;
      if (state.me?.mine && !mine && !state.me.lunch && !state.me.conceded) ring();
      if (state.me && !state.me.mine && !state.ask) state.buttons = false;    // someone else's turn
      break;
    }
    case "ask":
      state.ask = message;
      state.sent = state.suggested = false;
      state.other = "";
      state.buttons = false;
      state.mine = state.votes = null;
      status("");
      // A question outside the own turn, such as an auction. In the own turn the sound has been.
      if (!before && message.kind !== "ok" && message.by === undefined && !state.me?.mine) ring();
      break;
    case "hint":       // the partner would do this
      if (message.id === state.ask?.id && $("hint")) $("hint").textContent = `${called(message.who)} suggests: ${choiceOf(message)}`;
      return;
    case "votes":      // how a vote of the team stands
      if (message.id !== state.ask?.id || state.sent) return;
      state.votes = { ...message, since: performance.now() };
      return showVotes();
    case "decided":    // somebody else of the team answered, or the team's votes did
      if (message.id !== state.ask?.id) return;
      state.sent = true;
      state.votes = null;
      for (const each of $("sheet").querySelectorAll("button, input")) each.disabled = true;
      if (message.votes) {
        mark("sent", message.pick);
        if ($("hint")) $("hint").textContent = "The team has voted";
        return status(state.other = `Your team chose: ${choiceOf(message)}`);
      }
      return status(state.other = `${called(message.who)} chose: ${choiceOf(message)}`);    // also if this phone tapped a moment later
    case "team":       // who shares this seat; nobody when there are no names
      state.team = message.people || message.count ? message : null;
      if (!state.team) state.teaming = false;
      break;
    case "setup":
      state.setup = message.at ? message : null;
      remember(message);
      if (!state.setup) state.picking = "";
      if (state.setup?.at !== "menus") state.starting = false;
      break;
    case "boards":
      if (message.from === 0) state.custom = [];
      state.custom.push(...message.boards);
      break;
    case "clock":    // online, the time left for a turn: tenths of a second, which count down while it runs
      state.clock = message.left === undefined ? null : { ...message, since: performance.now() };
      showClock();
      if (!(state.clock?.up && state.clock.mine)) return;    // Drawing the page again would take away an amount that is being typed.
      break;
    case "wait":
      state.ask = null;
      state.sent = false;
      state.other = "";
      status("");
      break;
    case "gone":    // the seat was taken away, or the page is open twice
      stored("room", "");
      state.ended = true;
      state.problem = `This ${computer ? "page" : "phone"} no longer plays.`;
      socket?.close();
      break;
  }
  draw(message.t);
}

function showClock() {
  const clock = state.seat ? state.clock : null, place = $("clock");
  place.hidden = !clock;
  if (!clock) return;
  const left = Math.max(0, Math.ceil(clock.left / 10 - (clock.runs ? (performance.now() - clock.since) / 1000 : 0)));
  place.className = clock.up || left <= 10 ? "hurry" : "";
  place.textContent = clock.up ? "Time is up" : `${Math.floor(left / 60)}:${String(left % 60).padStart(2, "0")}`;
}
setInterval(showClock, 250);

// Every button that is a choice knows its number, so that the votes can be shown on it.
const numbered = (element, i) => { element.dataset.pick = i; return element; };
function mark(name, index) {
  for (const each of $("sheet").querySelectorAll("[data-pick]")) each.classList.toggle(name, Number(each.dataset.pick) === index);
}
function showVotes() {
  const { votes, mine, ask } = state, hint = $("hint");
  if (!ask?.vote || state.sent || !hint) return;
  for (const each of $("sheet").querySelectorAll("[data-pick]")) {
    const count = votes?.counts[each.dataset.pick] ?? 0;
    if (count) each.dataset.votes = count; else delete each.dataset.votes;
  }
  mark("voted", mine);
  const left = votes ? Math.max(0, Math.ceil(votes.left / 10 - (performance.now() - votes.since) / 1000)) : 0;
  const all = votes ? votes.counts.reduce((sum, count) => sum + count, 0) : 0;
  hint.textContent = all ? `${all} of ${votes.of} voted, ${left} s left` : "Your team votes";
}
setInterval(showVotes, 250);

let awake = null;
async function stayAwake() {
  try { awake = await navigator.wakeLock?.request("screen"); } catch { /* the phone may say no */ }
}
document.addEventListener("visibilitychange", () => {
  if (document.visibilityState !== "visible" || state.seat === 0) return;
  stayAwake();
  if (!socket && !state.ended) { tries = 0; connect(); }
  else if (state.away) { clearTimeout(timer); socket.close(); connect(); }
  else if (socket) send({ t: "here" });
});

// ---- on the Home Screen ----

// An iPhone can put this page on its Home Screen, where it opens without the browser's bars. That copy shares nothing
// with the browser, so the way there is the address: while the steps are shown, it also holds the secret of this seat.
// Only the copy on the Home Screen takes a secret from an address, and nobody sees one in an address at other times.
const app = navigator.standalone === true || matchMedia("(display-mode: standalone)").matches;
const apple = /iPhone|iPad|iPod/.test(navigator.userAgent) || (/Macintosh/.test(navigator.userAgent) && navigator.maxTouchPoints > 1);

function showSteps(on) {
  state.adding = on;
  history.replaceState(null, "", state.code ? `#${state.code}${on ? "." + key : ""}` : location.pathname);
  draw();
}
const offer = () => (apple && !app ? make("button", { type: "button", className: "link", on: () => showSteps(true) }, "Play in full screen") : null);
function steps() {
  const share = drawing([["path", { d: "M12 15V3M7.5 7L12 2.6 16.5 7M8 10.5H5.5V21h13V10.5H16", fill: "none", stroke: "currentColor", "stroke-width": 2, "stroke-linecap": "round", "stroke-linejoin": "round" }]], 24);
  share.setAttribute("aria-hidden", "true");
  return [make("h2", {}, "Put Suit Yourself on your Home Screen"),
    make("ol", { className: "steps" }, make("li", {}, "Tap Share ", share, " in the browser."), make("li", {}, "Choose “Add to Home Screen”, then “Add”."),
      make("li", {}, state.seat ? "Open it from there. You keep your place in this game." : "Open it from there.")),
    make("p", {}, "Next time, open it from the Home Screen and type the code from the big screen."),
    button("Back to the game", () => showSteps(false))];
}

// ---- what is on the screen ----

function join(event) {
  event?.preventDefault();
  const code = $("code").value.toUpperCase().replace(/[^0-9A-Z]/g, "");
  state.problem = code.length === 6 ? "" : "The code has six letters and numbers.";
  if (code.length === 6) {
    state.code = code;
    state.seats = [];
    state.ended = false;
    tries = 0;
    newKey();
    connect();
  }
  draw();
}

const seats = () => state.seats.map((seat) => {
  const name = seat.name || `Player ${seat.seat}`;
  return seat.team ? button(`Team up with ${name}`, () => sit(seat.seat, true)) : button(name, () => sit(seat.seat), "", { disabled: !seat.free });
});

// Before a name is sent. The policy opens in a new tab, so that this page keeps its place in the game.
// Whoever runs a relay of their own has their own rules, and our policy isn't true there.
const privacy = () => location.host !== OURS ? make("p", { className: "privacy" }, "Your name and moves go through this server. Whoever runs it can see them.") : make("p", { className: "privacy" }, "Your name and moves go through our server, which doesn’t record them today. Playing with a phone is for people of 13 and older. ", make("a", { href: "privacy", target: "_blank", rel: "noopener" }, "Privacy policy"));

// A mod has teams vote on everything and puts people in them by chance.
const anyTeam = () => [make("h2", {}, "Teams vote on every move"), make("p", {}, "You get into a team by chance. Everyone in it votes on what it does."),
  make("div", { id: "seats", className: "seats" }, button("Join a team", () => sit(1), "main"))];

function joining() {
  if (state.code && state.seats.length === 0) return [make("h2", {}, "Looking for the game")];
  if (state.code) {
    const free = state.seats.filter((seat) => seat.free || seat.team);
    if (!free.length) return [make("h2", {}, state.audience ? "You’re in the audience" : state.shut ? "This game takes no new phones" : "All four places are taken"), state.audience ? make("p", {}, "You can vote here when the game asks something.") : null].filter(Boolean);
    const typed = make("input", { id: "typed", className: "typed", value: $("typed")?.value ?? state.name, autocomplete: "nickname", spellcheck: false, enterKeyHint: "done" });
    typed.addEventListener("input", () => {
      state.naming = wrongWith(tidy(typed.value));
      $("naming").textContent = state.naming;
      typed.setAttribute("aria-invalid", String(!!state.naming));
    });
    typed.setAttribute("aria-describedby", "naming");
    typed.setAttribute("aria-invalid", String(!!state.naming));
    return [make("label", { htmlFor: "typed", className: "field" }, "Your name"), typed, make("p", { id: "naming", className: "naming", role: "alert" }, state.naming),
      ...(state.random ? anyTeam() : [make("h2", {}, state.seats.some((seat) => seat.team) ? "How do you want to play?" : "Which player are you?"),
        make("div", { id: "seats", className: "seats" }, ...seats())]), offer(), privacy()].filter(Boolean);
  }
  const input = make("input", { id: "code", value: "", className: "code", maxLength: 8, placeholder: "ABC234", autocomplete: "off", autocapitalize: "characters", spellcheck: false, enterKeyHint: "go" });
  input.setAttribute("aria-label", "Code");
  input.addEventListener("input", () => { if (/^[0-9A-Z]{6}$/i.test(input.value.replace(/[ -]/g, ""))) join(); });
  const form = make("form", {}, input, button("Join", null, "main", { type: "submit" }));
  form.className = "form";
  form.addEventListener("submit", join);
  return [make("h2", {}, "Type the code from the big screen"), form, offer(), privacy()].filter(Boolean);
}

// ---- the audience ----

let shown = 0;
function vote(pick) {
  state.vote = { id: state.poll.id, pick, code: state.code };
  send({ t: "vote", id: state.poll.id, pick });
  navigator.vibrate?.(15);
  draw("poll");
}
function audience() {
  const { poll, chosen } = state;
  const result = chosen ? [make("h2", {}, `The audience chose: ${chosen.chosen}`), make("p", {}, chosen.votes === 1 ? "With one vote" : `With ${number(chosen.votes)} votes`)] : [];
  if (!poll) return result;
  const mine = state.vote?.id === poll.id && state.vote.code === state.code ? state.vote.pick : -1;
  return [...result, make("p", { className: "hint" }, result.length ? "Next question for the audience" : "Question for the audience"), make("h2", {}, poll.text),
    ...poll.choices.map((choice, i) => {
      const each = button(choice, () => vote(i), i === mine ? "chosen" : "");
      each.setAttribute("aria-pressed", String(i === mine));
      return each;
    }), make("p", {}, mine < 0 ? "The match goes on meanwhile." : "You can change your vote until the time is up.")];
}

// ---- two people on one seat ----

const WAYS = [["Take turns", "Your partner can suggest"], ["First tap counts", "Either of you can answer"], ["Captain and helper", "One decides, one suggests"]];
const called = (name) => name || "Your partner";
const choiceOf = ({ pick, amount }) => (state.ask.kind === "number" && pick === 0 ? number(amount) : state.ask.choices[pick]?.label ?? "");
// Whether this phone's answer counts.
const decides = () => !state.team || state.team.decides === -1 || state.team.decides === state.team.you;

const voting = () => state.team?.how === 3;
const everybody = () => (state.team.count === 1 ? "only you right now" : `you and ${state.team.count - 1} other${state.team.count === 2 ? "" : "s"}`);

function openTeam() {
  state.teaming = true;
  state.how = state.team?.next ?? 0;
  state.naming = "";
  state.typedTeam = null;
  status("");
}
// The team's name and how it decides: asked when the second person joins, and both can change it later.
function teamForm() {
  const { team } = state;
  if (!team) return [make("h2", {}, "Joining the team")];
  const typed = make("input", { id: "team", className: "typed", value: $("team")?.value ?? state.typedTeam ?? team.name, autocomplete: "off", spellcheck: false, enterKeyHint: "done" });
  typed.addEventListener("input", () => {
    state.naming = wrongWith(tidy(typed.value));
    $("naming").textContent = state.naming;
    typed.setAttribute("aria-invalid", String(!!state.naming));
  });
  typed.setAttribute("aria-describedby", "naming");
  const ways = make("div", { className: "seats", role: "radiogroup", "aria-label": "How do you decide?" }, ...WAYS.map(([title, detail], i) => {
    const each = make("button", { type: "button", className: `b stop ${i === state.how ? "chosen" : ""}`, role: "radio", on: () => { state.how = i; draw(); } },
      make("span", {}, make("span", { className: "big" }, title), make("span", { className: "detail" }, detail)));
    each.setAttribute("aria-checked", String(i === state.how));
    return each;
  }));
  const other = voting() ? -1 : team.people.findIndex((person, i) => i !== team.you);
  return [make("label", { htmlFor: "team", className: "field" }, "Team name"), typed, make("p", { id: "naming", className: "naming", role: "alert" }, state.naming),
    ...(voting() ? [make("p", {}, `Everyone in the team votes: ${everybody()}.`)] : [make("h2", {}, "How do you decide?"), ways]),
    !voting() && state.how === 2 && team.captain === team.you ? button(`Make ${team.people[other].name || "your partner"} captain`, () => send({ t: "captain", person: other })) : null,
    !voting() && state.how === 2 ? make("p", {}, team.captain === team.you ? "You are the captain." : `${called(team.people[team.captain].name)} is the captain.`) : null,
    state.me && !voting() ? make("p", {}, "This counts from your team’s next turn.") : null,
    button("Continue", () => {
      const name = tidy(typed.value);
      if ((state.naming = wrongWith(name))) return draw();
      state.teaming = false;
      state.typedTeam = name;    // in case the game refuses it
      send({ t: "team", name, ...(voting() ? {} : { how: state.how }) });
      draw();
    }, "main")].filter(Boolean);
}
const teamLine = () => (state.team ? make("div", { className: "lines" }, line("Your team", make("span", {}, voting() ? everybody() : WAYS[state.team.next][0]), () => { openTeam(); draw(); }, true)) : null);

const SUITS = [["♠", "Spade"], ["♥", "Heart", "red"], ["♦", "Diamond", "red"], ["♣", "Club"]];

// ---- the grid of venture cards ----

// Who has which character, from the time in the menus. Games up to 0.1.6 only say the name of who took a card.
const known = new Map(), colors = new Map();
const COLORS = ["#c21f35", "#1d7a3f", "#7440b8", "#a05a00"];
function remember({ characters, players }) {
  if (!Array.isArray(characters) || !Array.isArray(players)) return;
  known.clear();
  characters.forEach((one, i) => known.set(one.name, i));
  for (const player of players) if (player.here && player.name) known.set(player.name, player.character);
}

// Lines of the own cards pay a bonus, so each card shows who took it: the face on their color, and a white frame around
// the own ones. Without a face there are letters.
function cards(ask) {
  const { me } = state, takers = new Map();
  const taker = ({ who, detail }) => {
    const id = who ?? detail;
    if (!takers.has(id)) {
      const player = ask.players?.[who], name = player?.name ?? detail, mine = who === undefined ? name === me?.name : who + 1 === me?.player;
      if (!mine && !colors.has(name)) colors.set(name, COLORS[colors.size % COLORS.length]);
      takers.set(id, { name, mine, character: player?.character ?? (mine ? me.character : known.get(name) ?? -1),
        color: /^#[0-9a-f]{6}$/.test(player?.color) ? player.color : mine ? "#1b5fb8" : colors.get(name) });
    }
    return takers.get(id);
  };
  const sign = (element, { name, mine, character, color }) => {
    element.classList.add("taken");
    element.classList.toggle("mine", mine);
    element.style.setProperty("--who", color);
    element.replaceChildren(picture(character >= 0 ? `f${character}` : "", make("span", { className: "letters" }, Array.from(name).slice(0, 2).join(""))));
    return element;
  };
  const grid = make("div", { className: "cards" }, ...ask.choices.map((choice, i) => {
    const card = numbered(make("button", { type: "button", disabled: !choice.on, on: () => pick(i) }, choice.label), i);
    if (choice.on || !choice.detail) return card;
    const who = taker(choice);
    card.setAttribute("aria-label", `${choice.label}, taken by ${who.mine ? "you" : who.name}`);
    return sign(card, who);
  }));
  grid.style.gridTemplateColumns = `repeat(${ask.wide}, 1fr)`;
  const all = [...takers.values()].sort((a, b) => b.mine - a.mine);
  return [all.length ? make("ul", { className: "takers" }, ...all.map((who) => make("li", {}, sign(make("span", {}), who), who.mine ? "You" : who.name))) : null, grid];
}

function owned(me) {
  const list = (title, rows) => make("section", {}, make("h3", {}, title),
    rows.length ? make("ul", {}, ...rows.map(([a, b]) => make("li", {}, make("span", {}, a), make("span", {}, b)))) : make("p", {}, "None yet"));
  const goal = make("div", { className: "goal" }, make("div", { className: "row" }, make("span", {}, `Net worth ${number(me.worth)}`), make("span", {}, `Target ${number(me.target)}`)));
  goal.append(make("progress", { max: Math.max(me.target, 1), value: Math.max(0, me.worth), "aria-label": "Net worth" }));
  return [
    make("div", { className: "row" },
      make("div", {}, make("span", { className: "label" }, `Cash, level ${me.level}`), make("span", { className: "big cash" }, picture("m27"), number(me.cash))),
      make("div", { className: "suits" }, ...SUITS.map(([sign, name, red], i) => {
        const drawn = pictures.has(`m${i}`);
        const card = make("span", { className: `${me.suits[i] ? `have ${red || ""}` : ""} ${drawn ? "drawn" : ""}` }, picture(`m${i}`, sign));
        card.setAttribute("role", "img");
        card.setAttribute("aria-label", me.suits[i] ? name : `${name}, missing`);
        return card;
      }))),
    goal,
    list("Your shops", me.shops.map((shop) => [shop.name, `${number(shop.value)}, price ${number(shop.price)}`])),
    list("Your stocks", me.stocks.map((stock) => [`${stock.name}, ${stock.count} shares`, number(stock.count * stock.price)])),
  ];
}

function pick(index, more = {}) {
  if (!state.ask || state.sent) return;
  if (state.ask.vote) {    // can be changed until the time is up
    state.mine = index;
    send({ t: "pick", id: state.ask.id, pick: index, ...more });
    navigator.vibrate?.(15);
    return showVotes();
  }
  if (state.ask.by !== undefined) {    // the partner decides, and this is only a suggestion
    state.suggested = true;
    send({ t: "pick", id: state.ask.id, pick: index, ...more });
    for (const each of $("sheet").querySelectorAll(".sent")) each.classList.remove("sent");
    pressed?.classList.add("sent");
    return navigator.vibrate?.(15);
  }
  state.sent = true;
  send({ t: "pick", id: state.ask.id, pick: index, ...more });
  navigator.vibrate?.(15);
  for (const each of $("sheet").querySelectorAll("button, input")) each.disabled = true;
  pressed?.classList.add("sent");
  status("Sending your choice");
}
const tap = (k) => { send({ t: "tap", k }); flash(); };
// The button that was tapped last. Buttons that stay on the screen light up for a moment.
let pressed = null;
document.addEventListener("click", ({ target }) => { pressed = target.closest?.("button"); }, true);
function flash() {
  navigator.vibrate?.(15);
  const each = pressed;
  each?.classList.add("sent");
  setTimeout(() => each?.classList.remove("sent"), 180);
}

function controller() {
  const press = (label, k, kind = "") => {
    const each = button(label, () => tap(k), kind);
    each.dataset.k = k;
    return each;
  };
  const way = (k, name, d) => {
    const each = press(arrow(d), k);
    each.setAttribute("aria-label", name);
    return each;
  };
  const extra = [press("1", "1"), press("2", "2"), press("+", "plus"), press("−", "minus")];
  return [
    make("div", { className: "pad" }, way("up", "Up", "M5 15l7-7 7 7"), way("left", "Left", "M15 5l-7 7 7 7"), way("right", "Right", "M9 5l7 7-7 7"), way("down", "Down", "M5 9l7 7 7-7")),
    make("div", { className: "okback" }, press("Back", "b"), press("OK", "a", "main")),
    make("div", { className: "small" }, ...extra),
  ];
}

function amount(ask) {
  const least = ask.min, most = Math.max(ask.max, ask.min);
  const input = make("input", { type: "text", inputMode: "numeric", value: String(least), "aria-label": "Amount" });
  const slider = make("input", { type: "range", min: least, max: most, value: least, "aria-label": "Amount" });
  const now = () => Math.min(most, Math.max(least, Number(input.value.replace(/\D/g, "")) || 0));
  const set = (value) => { input.value = slider.value = String(Math.min(most, Math.max(least, value))); };
  input.addEventListener("change", () => set(now()));
  slider.addEventListener("input", () => { input.value = slider.value; });
  const less = button("−", () => set(now() - 1)), more = button("+", () => set(now() + 1));
  less.setAttribute("aria-label", "One less");
  more.setAttribute("aria-label", "One more");
  return [make("div", { className: "amount" }, less, input, more), most <= 1000 && most > 1 ? slider : null, make("p", { className: "label" }, `Up to ${number(most)}`),
    numbered(button("OK", () => pick(0, { amount: now() }), "main"), 0), numbered(button("Back", () => pick(1)), 1)].filter(Boolean);
}

function question(ask) {
  const words = (ask.text || ask.title).replace(/ Select the amount, then press \S+\.$/, "");
  const title = (text) => (text ? make("h2", {}, text) : null);
  const plain = (choice, i, kind) => numbered(button(choice.detail ? make("span", {}, choice.label) : choice.label, () => pick(i), kind, { disabled: !choice.on }), i);
  const stops = () => ask.choices.map((choice, i) => {
    if (choice.label === "Back" && !choice.detail) return plain(choice, i, "");
    const each = make("button", { type: "button", className: "b stop", disabled: !choice.on, on: () => pick(i) }, choice.art ? picture(choice.art) : null,
      make("span", {}, make("span", { className: "big" }, choice.label), choice.detail ? make("span", { className: "detail" }, choice.detail) : null));
    return numbered(each, i);
  });
  const roll = () => numbered(make("button", { type: "button", className: "b main roll", on: () => pick(0) }, picture("dice", die()), make("span", { className: "big" }, "Roll")), 0);
  switch (ask.kind) {
    case "dice":
      return [roll(), ...ask.choices.slice(1).map((choice, i) => plain(choice, i + 1, ""))];
    case "walk": return [title(`You rolled ${ask.steps}. Where do you stop?`), ...stops()];
    case "squares": return [title(words || "Choose a square"), ...stops()];
    case "look": return [title("Look at the big screen"), ...controllerFor(ask)];
    case "number": return [title(words || "How many?"), ...amount(ask)];
    case "cards": return [title("Pick a venture card"), ...cards(ask)];
    case "pad": {
      const press = (choice, i, kind) => button(choice.label, () => { send({ t: "pick", id: ask.id, pick: i }); flash(); }, kind, { disabled: !choice.on });
      const last = ask.choices.length - 1;
      return [title(words), ask.choices.length === 1 ? make("p", {}, "Look at the big screen") : make("div", { className: "two" }, ...ask.choices.slice(0, last).map((choice, i) => press(choice, i, "wide"))), press(ask.choices[last], last, "main wide"), more()];
    }
    case "buttons": return [title(words || "Look at the big screen"), ...controller()];
    case "ok": return [words ? make("p", {}, words) : title("Look at the big screen"), ...ask.choices.map((choice, i) => plain(choice, i, i === 0 ? "main" : ""))];
    default: {
      // The turn's own menu: rolling is what players do nearly every time.
      if (ask.choices[0]?.label === "Roll")
        return [roll(), make("div", { className: "two" }, ...ask.choices.slice(1).map((choice, i) => plain(choice, i + 1, "")))];
      return [title(words), ...(ask.choices.some((choice) => choice.detail) ? stops() : ask.choices.map((choice, i) => plain(choice, i, i === 0 && choice.on ? "main" : "")))];
    }
  }
}
// The same question on the phone of somebody who can only suggest an answer.
function suggestion(ask) {
  const who = called(ask.by), only = ["pad", "buttons", "look", "ok"].includes(ask.kind);
  const then = state.team?.after === state.team?.you && state.team?.next !== 2 ? make("p", {}, "You decide next turn") : null;
  return only ? [make("h2", {}, `${who} is playing`), ask.text ? make("p", {}, ask.text) : null, then]
    : [make("p", { className: "hint" }, `${who} decides. What would you do?`), ...question(ask), then];
}
const controllerFor = (ask) => [...controller().slice(0, 1), numbered(button("Done", () => pick(ask.choices.length - 1), "main"), ask.choices.length - 1)];

const more = () => make("button", { type: "button", className: "link", on: () => { state.buttons = !state.buttons; draw(); } }, state.buttons ? "Hide the buttons" : "Show all buttons");

// Whose turn it is within the team.
function turnOf() {
  const { team } = state;
  if (!team || team.decides < 0) return "Your turn";
  if (team.how === 2) return team.captain === team.you ? "Captain" : "Helper";
  return decides() ? "Your turn" : `${called(team.people[team.decides].name)} decides`;
}

function draw(cause = "") {
  const { me, ask, seat } = state, main = $("main"), sheet = $("sheet");
  // Somebody else took a seat while a name is being typed: the keyboard must stay open.
  if (cause === "seats" && !seat && document.activeElement?.id === "typed" && state.random === !!$("seats")?.querySelector(".main")) return state.random ? undefined : $("seats").replaceChildren(...seats());
  const naming = cause === "poll" && document.activeElement?.id === "typed";
  $("name").textContent = seat ? me?.name || state.name || `Player ${seat}` : "Suit Yourself";
  $("turn").textContent = !seat ? state.audience && state.code ? "Audience" : "" : ask || me?.mine ? turnOf() : me ? `${me.turn}’s turn` : "";
  $("sound").hidden = !seat;
  const character = seat ? me?.character ?? state.setup?.character ?? -1 : -1;
  if ($("face").dataset.of !== String(character)) $("face").replaceChildren(face(character) ?? "");
  $("face").dataset.of = character;
  main.className = seat && (me || state.setup?.at === "menus") ? me && !state.teaming && !state.adding ? "own" : "" : "middle";
  const problem = state.problem ? [make("p", { role: "status" }, state.problem)] : [];
  const typing = state.teaming && !state.problem && $("team") && !["", "name", "team"].includes(cause);    // a team's name
  if (!typing && !naming && (!(cause === "ask" || cause === "wait") || !seat))
    main.replaceChildren(...problem, ...(state.ended ? [] : state.adding ? steps() : !seat ? joining() : state.teaming ? teamForm() : me ? owned(me) : state.setup ? setup(state.setup) : waiting()),
      ...(seat && !state.ended && !state.adding && !state.picking && !state.teaming ? [teamLine(), offer()] : []).filter(Boolean));
  // While someone types an amount or scrolls a list, news about the match must not take it away.
  if ((cause === "me" || cause === "setup" || cause === "seats" || cause === "boards" || cause === "team") && seat && ask && !sheet.hidden) return;
  let inside = [];
  if (seat && !state.problem && !state.teaming) {
    if (state.buttons) inside = [...controller(), more()];
    else if (ask?.by !== undefined) inside = suggestion(ask).filter(Boolean);
    else if (ask) inside = [state.team ? make("p", { id: "hint", className: "hint" }, ask.first ? "The first tap counts" : "") : null, ...question(ask)].filter(Boolean);
    else if (me?.conceded) inside = [make("h2", {}, "You conceded"), make("p", {}, "The computer plays your place to the end.")];
    else if (me?.lunch) inside = [make("h2", {}, "The computer plays for you"), state.returning ? make("p", {}, "You’re back when your next choice comes.") : button("I’m back", () => { state.returning = true; send({ t: "back" }); draw(); }, "main")];
    else if (me) inside = [make("h2", {}, state.clock?.up && state.clock.mine ? "Time is up. The computer finishes your turn." : me.mine ? "Look at the big screen" : `${me.turn} is playing`), me.mine && decides() ? more() : null].filter(Boolean);
    else if (state.setup) inside = setupSheet(state.setup);
    else if (state.loading) inside = [];
    else if (state.over) inside = seat === 1 ? [button("Continue", () => tap("a"), "main"), button("Close the results", () => tap("b")), make("div", { className: "two" }, button("Left", () => tap("left")), button("Right", () => tap("right"))), more()] : [];    // the first controller has these screens
    else if (seat === 1 || state.choosing) inside = controller();
    else inside = [more()];
  }
  if (!seat && state.code && !state.problem && !state.ended && !state.adding) inside = audience();
  sheet.hidden = inside.length === 0;
  document.body.classList.toggle("alone", sheet.hidden);
  sheet.replaceChildren(...inside);
  if (cause === "ask") sheet.scrollTop = 0;
  showVotes();
}

// ---- setting up a match ----

const BROKE = ["", "When one player goes bankrupt", "When two players go bankrupt", "When three players go bankrupt"];
// The choice shows at once. The game answers with what it took.
const set = (what, value) => {
  state.picking = "";
  state.setup[what] = value;
  if (what === "board") {
    const custom = state.custom.find((one) => one.value === value);
    state.setup.custom = custom ? 1 : 0;
    state.setup.boardName = custom?.name ?? state.setup.boards[value].name;
    if (custom) state.setup.easy = custom.easy;
  }
  if (what === "character") state.setup.players[state.seat - 1].character = value;
  send({ t: "set", what, value });
  draw();
};
const change = (what) => () => { state.picking = what; draw(); $("main").scrollTop = 0; };

// A line of the form: what it is, and what is chosen. Only the player who sets up the match can change most of them.
function line(label, value, what, mayChange) {
  const words = [make("span", { className: "what" }, label), make("span", { className: "now" }, value)];
  return mayChange ? make("button", { type: "button", className: "line", on: typeof what === "string" ? change(what) : what }, ...words) : make("div", { className: "line" }, ...words);
}

function setup(match) {
  if (match.at === "title") {
    return match.lead ? [make("h2", {}, "Ready to play?"), make("p", {}, "The game is on its title screen.")] : waiting();
  }
  const character = (id) => match.characters[id]?.name || "Any character";
  if (state.picking) {
    const choose = (title, all, chosen, what) => [make("h2", {}, title),
      ...all.filter((one) => one.on).map((one) => button(what === "character" && one.value >= 0 ? make("span", { className: "with" }, face(one.value), one.name) : one.name, () => set(what, one.value), one.value === chosen ? "chosen" : "", { disabled: !!one.taken }))];
    if (state.picking === "character") {
      const taken = new Set(match.players.map((player) => player.character).filter((id) => id >= 0 && id !== match.character));
      return choose("Choose your character", [{ name: "Any character", on: 1, value: -1 }, ...match.characters.map((one, value) => ({ ...one, value, taken: taken.has(value) }))], match.character, "character");
    }
    if (state.picking === "board") {
      const custom = state.custom.map((one) => button(make("span", {}, make("span", { className: "big" }, one.name), make("span", { className: "detail" }, one.easy ? "Easy Rules" : "Standard Rules")), () => set("board", one.value), one.value === match.board ? "stop chosen" : "stop"));
      return [...choose("Choose a board", match.boards.map((one, value) => ({ ...one, value })), match.board, "board"),
        ...(custom.length ? [make("h2", {}, "Your custom boards"), ...custom] : [])];
    }
    if (state.picking === "easy") return choose("Choose the rules", [{ name: "Easy Rules", on: 1, value: 1 }, { name: "Standard Rules", on: 1, value: 0 }], match.easy, "easy");
    if (state.picking === "broke") return choose("When does the match end early?", BROKE.map((name, value) => ({ name, value, on: value > 0 })), match.broke, "broke");
  }
  const lead = !!match.lead, target = make("div", { className: "line" }, make("span", { className: "what" }, "Target"), make("span", { className: "now" }, number(match.target)));
  if (lead) {
    const step = (sign, by, word) => {
      const each = button(sign, () => set("target", Math.min(Math.max(match.target + by, match.least), match.most)), "step", { disabled: by < 0 ? match.target <= match.least : match.target >= match.most });
      each.setAttribute("aria-label", word);
      return each;
    };
    target.append(step("−", -match.step, "Lower target"), step("+", match.step, "Higher target"));
  }
  return [make("h2", {}, "New match"),
    make("div", { className: "lines" },
      line("You play as", make("span", { className: "with" }, face(match.character), character(match.character)), "character", true),
      line("Board", match.boardName ?? match.boards[match.board].name, "board", lead),
      line("Rules", match.easy ? "Easy Rules" : "Standard Rules", "easy", lead && !match.custom),
      target,
      line("Ends early", BROKE[match.broke], "broke", lead)),
    make("section", {}, make("h3", {}, "Players"),
      make("ul", {}, ...match.players.map((player, i) => make("li", { className: "who" }, player.here ? face(player.character) : null, make("span", {}, player.here ? player.name || `Player ${i + 1}` : "Computer player"),
        make("span", {}, !player.here ? "" : i + 1 === state.seat ? computer ? "You" : "This phone" : character(player.character))))))];
}

function start() {
  state.starting = true;
  send({ t: "start" });
  setTimeout(() => { if (state.starting) { state.starting = false; draw(); } }, 20000);    // it didn't
  draw();
}

function setupSheet(match) {
  if (state.picking) return [button("Back", () => { state.picking = ""; draw(); })];
  if (!match.lead) return [make("h2", {}, "Waiting for the match to start"), more()];
  if (match.at === "title") {
    return match.busy ? [make("h2", {}, "The game is on its way")] : [button("Set up a match", () => { match.busy = 1; send({ t: "begin" }); draw(); }, "main"), make("p", {}, "It continues with the save that the game suggests."), more()];
  }
  if (state.starting) return [make("h2", {}, "The match is starting")];
  return [button("Start the match", start, "main"), make("p", {}, "The game goes through its menus by itself."), more()];
}

function waiting() {
  if (state.loading) return [make("h2", {}, "The match is starting"), make("p", {}, "Look at the big screen.")];
  if (state.over) return [make("h2", {}, "The match is over"), make("p", {}, state.seat === 1 ? "The big screen shows the winner." : "The big screen shows the winner. Player 1 continues.")];
  if (state.choosing) return [make("h2", {}, "Choose your character"), make("p", {}, `You are player ${state.seat}. Wait until the big screen shows your turn.`)];
  return state.seat === 1
    ? [make("h2", {}, "Set up the match on the big screen"), make("p", {}, `${computer ? "The buttons here move" : "Your phone moves"} through the game’s menus.`)]
    : [make("h2", {}, "You’re in"), make("p", {}, "Player 1 sets up the match.")];
}

showSound();

// The game's window can show an address with the code in it: https://…/#ABC234. The Home Screen always opens the address
// it was given, so that counts once; after that comes the last room, which may still be open.
const [, given, secret] = /^#([0-9A-Z]{6})(?:\.([0-9a-f]{32}))?$/i.exec(location.hash) ?? [];
const first = !app || (!!given && stored("opened") !== location.hash);
if (app && first && secret) {
  key = stored("key", secret.toLowerCase());
  stored("room", given.toUpperCase());
}
if (app) stored("opened", location.hash);
else if (secret) history.replaceState(null, "", `#${given}`);
state.code = (first ? given : stored("room"))?.toUpperCase() || "";
state.resuming = !first;
if (state.code) {
  newKey();
  connect();
}
draw();
if (computer) $("code")?.focus();    // on a phone this would open the keyboard at once
