// Which titles, descriptions and names the public list of rooms doesn't show. It catches the usual words and simple
// tricks, no more: a host can remove whoever gets through. Nothing outside the list is checked.
//
// The words are written with ROT13, so that nobody has to read them here.
function read(words: string): string[] {
  return words.replace(/[a-z]/g, (c) => String.fromCharCode((c.charCodeAt(0) - 97 + 13) % 26 + 97)).split(" ");
}

// Never part of a harmless word.
const ANYWHERE = read(
  "shpx avttre avttn snttbg ovgpu juber ergneq cbea uvgyre jvpufre sbgmr raphyre");
// Harmless inside others, as in Scunthorpe.
const WHOLE = new Set(read(
  "phag fuvg ohyyfuvg fuvggl xvxr encr encrq encvfg encvfgf genaal fcvp puvax pbba anmv snt jnax jnaxre " +
  "chffl pbpx phz cnxv tbbx jrgonpx qlxr fyhg gjng xlf nffubyr nefpuybpu uherafbua fpuynzcr chgnva pbaaneq " +
  "fnybcr raphyr chgr chgn chgb znevpba pnoeba zvreqn cbyyn pnmmb gebvn chggnan"));

const LOOKS_LIKE: Record<string, string> = { 0: "o", 1: "i", 3: "e", 4: "a", 5: "s", 7: "t", "@": "a", $: "s", "!": "i" };

export function isOffensive(text: string): boolean {
  const plain = text.normalize("NFKD").replace(/[\p{M}\p{Cf}]/gu, "").toLowerCase();
  // "!" at the end of a word is only an exclamation mark.
  const letters = plain.replace(/!+(?=\s|$)/g, " ").replace(/[013457@$!]/g, (c) => LOOKS_LIKE[c]);
  const words = letters.split(/[^\p{L}]+/u).filter((word) => word !== "");
  // Letters written apart: "b a d".
  for (const [run] of letters.matchAll(/(?<!\p{L})\p{L}(?:[^\p{L}]+\p{L}(?!\p{L}))+/gu)) words.push(run.replace(/[^\p{L}]/gu, ""));
  return words.some((word) => [word, word.replace(/(.)\1{2,}/gu, "$1"), word.replace(/(.)\1{2,}/gu, "$1$1")].some((w) =>
    ANYWHERE.some((bad) => w.includes(bad)) || WHOLE.has(w) || (w.endsWith("s") && WHOLE.has(w.slice(0, -1)))));
}

// Ways to reach somebody outside the game: e-mail, @names, web addresses and invites, telephone numbers. The endings are
// those that no sentence has after a full stop without a space, as "me" or "it" could be; with a "/" any ending counts.
const LINK = /https?:|www\.|[\p{L}\p{N}]\.(?:com|net|org|gg|io|tv|co|uk|fr|eu|app|dev|link|xyz|info|ly|ru|live)(?![\p{L}\p{N}])|[\p{L}\p{N}]\.\p{L}{2,}\/[\p{L}\p{N}]/iu;
const DATE = /(?<!\d)(?:\d{4}[-./]\d{1,2}[-./]\d{1,2}|\d{1,2}[-./]\d{1,2}[-./]\d{4})(?!\d)/g;
const ROUND = /(?<!\d)[1-9]0{6,}(?!\d)/g;  // Gold.

export function hasContact(text: string, numbers = true): boolean {
  const plain = text.normalize("NFKC").replace(/\p{Cf}/gu, "");
  return /@[\p{L}_]/u.test(plain) || LINK.test(plain) ||
    (numbers && /(?:\p{Nd}[\s()+./-]*){7}/u.test(plain.replace(DATE, " x ").replace(ROUND, " x ")));
}

// Characters that turn the text around, take no space or break the line.
export function hasOddCharacters(text: string): boolean {
  return /[\p{C}\p{Zl}\p{Zp}]/u.test(text);
}
