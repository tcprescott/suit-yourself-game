// The filter for the public list. The bad words are written with ROT13 here too.
import assert from "node:assert";
import { test } from "node:test";
import { hasContact, hasOddCharacters, isOffensive } from "../src/words.ts";

const rot13 = (text) => text.replace(/[a-z]/gi, (c) => String.fromCharCode(c.charCodeAt(0) + (c.toLowerCase() < "n" ? 13 : -13)));

test("usual words and simple tricks", () => {
  for (const text of ["shpx", "Zbgureshpxre", "f.u.v.g", "shhhhpx", "fuvgf", "Fuvg!!!", "chgnva"].map(rot13)) assert.ok(isOffensive(text), text);
  assert.ok(isOffensive(rot13("fuvg").replace("i", "1").replace("s", "$")));
  assert.ok(isOffensive(rot13("s h p x") + " this"));
  assert.ok(isOffensive(rot13("ovgpu").replace("i", "í")));
});

test("harmless names and titles", () => {
  for (const text of ["Quick game, all welcome!", "Scunthorpe United", "Essex", "Cockburn", "Dick Tracy", "Therapist", "Niger", "Shitake lovers",
    "New players are fine. About an hour.", "Trodain Castle", "a b c d e", "60 s, 2/4", "Grapes", "Raccoon City", "Spicy", "Bonne soirée à tous", "Ñandú", "Reputation"])
    assert.ok(!isOffensive(text), text);
});

test("characters that play tricks", () => {
  assert.ok(hasOddCharacters("abc\u202Edef") && hasOddCharacters("a\u200Bb") && hasOddCharacters("a\u2028b"));
  assert.ok(!hasOddCharacters("Fête à 4, ¿sí?"));
});

test("ways to reach somebody", () => {
  for (const text of ["me@example.com", "add @some_one", "discord.gg/abc123", "https://example.org", "see www.example", "example.com", "t.me/abc", "call 555-123-4567",
    "+44 (0)20 7946 0000", "5551234", "ｅｘａｍｐｌｅ．ｃｏｍ"]) assert.ok(hasContact(text), text);
  for (const text of ["Quick game, all welcome!", "An hour.Me and a friend", "8 @ night", "2026-12-31, 20:00", "31.12.2026", "Target 1000000", "60 s, 2/4, 1.5x", "e.g. this one", "Lvl 99"])
    assert.ok(!hasContact(text), text);
  assert.ok(!hasContact("Board 12345678", false) && hasContact("example.com", false));
});
