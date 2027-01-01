// The start of an IPv6 address, so many groups of 16 bits, or a whole IPv4 one. A home has at least 2^64 IPv6 addresses,
// which are 4 groups, but anybody can get 2^80, which are 3. Some mobile networks share those among many people.
export const HOME = 4, WIDE = 3;
export function prefixOf(address: string, groups: number): string {
  if (address.includes(":") && !address.includes(".")) {
    const [start, end] = address.split("::");
    const parts = start === "" ? [] : start.split(":");
    if (end !== undefined) {
      const rest = end === "" ? [] : end.split(":");
      while (parts.length + rest.length < 8) parts.push("0");
      parts.push(...rest);
    }
    return parts.slice(0, groups).map((part) => parseInt(part, 16).toString(16)).join(":");
  }
  return address;
}

export function addressOf(request: Request): string { return request.headers.get("CF-Connecting-IP") ?? ""; }

// Tells whether two connections come from the same network, without keeping the address itself. The key is a secret of the
// Worker. It must not be in the storage of a room or the list: Cloudflare can restore that for 30 days, and with the key
// an address could be worked out by trying them all.
export async function networkOf(request: Request, secret: string, purpose: string, groups: number): Promise<string> {
  const encoder = new TextEncoder();
  const key = await crypto.subtle.importKey("raw", encoder.encode(secret), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
  const sum = await crypto.subtle.sign("HMAC", key, encoder.encode(`${purpose} ${prefixOf(addressOf(request), groups)}`));
  return [...new Uint8Array(sum).subarray(0, 12)].map((b) => b.toString(16).padStart(2, "0")).join("");
}

// Without the secret there is no public list and no ban, and rooms work as before.
export function networkKey(env: { NETWORK_KEY?: string }): string | undefined {
  return (env.NETWORK_KEY?.length ?? 0) >= 16 ? env.NETWORK_KEY : undefined;
}
