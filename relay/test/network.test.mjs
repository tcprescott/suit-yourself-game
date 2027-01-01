// Which addresses count as one network.
import assert from "node:assert";
import { test } from "node:test";
import { HOME, networkOf, prefixOf, WIDE } from "../src/network.ts";

test("prefixes", () => {
  assert.equal(prefixOf("203.0.113.9", WIDE), "203.0.113.9");
  assert.equal(prefixOf("2001:0db8:1:2:3:4:5:6", HOME), "2001:db8:1:2");
  assert.equal(prefixOf("2001:db8:1:ffff::1", WIDE), prefixOf("2001:db8:1::", WIDE));
  assert.notEqual(prefixOf("2001:db8:1:ffff::1", HOME), prefixOf("2001:db8:1::", HOME));
  assert.notEqual(prefixOf("2001:db8:2::1", WIDE), prefixOf("2001:db8:1::1", WIDE));
  assert.equal(prefixOf("::1", WIDE), "0:0:0");
});

test("the same network in two rooms doesn't look the same", async () => {
  const request = new Request("http://relay/", { headers: { "CF-Connecting-IP": "2001:db8:1:2::3" } });
  assert.equal(await networkOf(request, "key", "a", WIDE), await networkOf(request, "key", "a", WIDE));
  assert.notEqual(await networkOf(request, "key", "a", WIDE), await networkOf(request, "key", "b", WIDE));
  assert.notEqual(await networkOf(request, "key", "a", WIDE), await networkOf(request, "other key", "a", WIDE));
});
