// Finds the room that a connection asks for. The room itself is in room.ts.
import { addressOf, networkKey, prefixOf, WIDE } from "./network";
import { refuse, type RoomEnv } from "./room";
import { ErrorCode, normalizeCode, randomCode, VERSION } from "./protocol";

export { RoomList } from "./list";
export { Room } from "./room";

export default {
  async fetch(request: Request, env: RoomEnv): Promise<Response> {
    if (request.method !== "GET" || request.headers.get("Upgrade")?.toLowerCase() !== "websocket")
      return new Response("This is the Suit Yourself relay. The game connects to it.\n", { status: 426 });

    // A browser says which site a page is from. Only our own page may use the relay, and only as a phone.
    const url = new URL(request.url);
    const origin = request.headers.get("Origin");
    if (origin !== null && (origin !== url.origin || !/^\/v\d+\/phone\//.test(url.pathname)))
      return new Response("Only the relay's own page can do that.\n", { status: 403 });

    const [, version, action, typed, ...more] = url.pathname.split("/");
    const isPhone = action === "phone";
    if (version !== `v${VERSION}`)
      return refuse(isPhone, /^v\d+$/.test(version) ? ErrorCode.WrongVersion : ErrorCode.BadMessage);
    // Or somebody with many IPv6 addresses could try codes without end.
    const address = prefixOf(addressOf(request), WIDE);

    if (action === "create" && typed === undefined) {
      if (env.CREATE_LIMIT && !(await env.CREATE_LIMIT.limit({ key: address })).success)
        return refuse(false, ErrorCode.TooManyTries);
      // A host that lost its connection asks for its room. The limit above counts wrong tries too.
      const old = url.searchParams.get("code");
      if (old !== null) {
        const code = normalizeCode(old);
        return code ? env.ROOMS.getByName(code).fetch(request) : refuse(false, ErrorCode.NoSuchRoom);
      }
      for (;;) {
        const response = await env.ROOMS.getByName(randomCode()).fetch(request);
        if (response.status !== 409) return response;  // 409: the code is in use.
      }
    }
    if (action === "rooms" && typed === undefined) {
      if (!networkKey(env)) return refuse(false, ErrorCode.BadMessage);  // As from a relay that has no list.
      if (env.JOIN_LIMIT && !(await env.JOIN_LIMIT.limit({ key: address })).success) return refuse(false, ErrorCode.TooManyTries);
      return env.LIST.getByName("all").fetch(request);
    }
    const isListed = action === "listed";
    if ((action !== "join" && action !== "watch" && !isPhone && !isListed) || typed === undefined || more.length) return refuse(isPhone, ErrorCode.BadMessage);
    if (env.JOIN_LIMIT && !(await env.JOIN_LIMIT.limit({ key: address })).success)
      return refuse(isPhone, ErrorCode.TooManyTries);
    if (isListed) {
      if (!networkKey(env)) return refuse(false, ErrorCode.NotListed);
      const listed = /^[0-9A-Z]{12}$/.test(typed) ? await env.LIST.getByName("all").codeOf(typed) : undefined;
      return listed ? env.ROOMS.getByName(listed).fetch(request) : refuse(false, ErrorCode.NotListed);
    }
    let code: string | undefined;
    try {
      code = normalizeCode(decodeURIComponent(typed));
    } catch {
      // Not text at all.
    }
    if (!code) return refuse(isPhone, ErrorCode.NoSuchRoom);
    // A code only for watching leads to the room without telling the room's own.
    if (action === "watch") {
      const room = await env.ROOMS.getByName(code).leadsTo();
      if (room) return env.ROOMS.getByName(room).fetch(request);
    }
    return env.ROOMS.getByName(code).fetch(request);
  },
} satisfies ExportedHandler<RoomEnv>;
