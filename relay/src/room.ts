// One room: up to four players, phones that talk only to the host, and watchers who
// only listen to the players. It passes messages on and knows nothing about the game.
//
// Cloudflare removes a quiet room from memory and keeps its connections open, so
// everything that matters is in storage or attached to a connection.
import { DurableObject } from "cloudflare:workers";
import type { ListedRoom, RoomList } from "./list";
import { HOME, networkKey, networkOf, WIDE } from "./network";
import {
  ErrorCode, errorMessage, EVERYONE, FEATURE_LIST, HOST, isValidName, KNOWN_FEATURES, type Listing, ListState, MAX_BOARD_NAME, MAX_DATA, MAX_FROM_PHONE,
  MAX_NAME, MAX_PHONES, MAX_PLAYERS, MAX_TO_PHONE, MAX_WATCHERS, message, Msg, normalizeCode, randomCode, readListing, readString, readText, utf8Length, Watching,
} from "./protocol";
import { hasContact, hasOddCharacters, isOffensive } from "./words";

export interface RoomEnv {
  ROOMS: DurableObjectNamespace<Room>;
  LIST: DurableObjectNamespace<RoomList>;
  CREATE_LIMIT?: RateLimit;
  JOIN_LIMIT?: RateLimit;
  STATS?: AnalyticsEngineDataset;
  NETWORK_KEY?: string;  // A secret, see network.ts.
  PRINT_STATS?: string;
  ONE_NETWORK?: string;  // For tests: no limits per network in the list.
}

interface State {
  code: string;
  build: number;
  maxPlayers: number;
  closesAt: number;
  features: number;     // Those that both the host's game and this relay know.
  keyHash?: string;     // Of the secret with which the host can come back.
  waiting?: boolean;    // For the host.
  watching?: Watching;
  watchCode?: string;
  phonesOnly?: boolean; // The host was away, and a match can't take players in again.
  listing?: Listing;    // The host wants the room in the public list.
  onList?: boolean;     // The list may know of it.
  banned?: string[];    // Networks, as this room compares them.
  match?: { board: string; startedAt: number; players: number; dropped: number };
}

interface Member {
  phone: boolean;
  watcher?: boolean;
  asking?: boolean;   // To watch. Hears nothing before the host says yes.
  code?: string;      // What this one is told instead of the room's: a watcher's own, or none for a stranger from the list.
  id: number;
  name: string;
  network?: string;   // Of a player, for a ban.
  listNetworks?: [home: string, wide: string];  // Of the host, for the list.
  left?: boolean;     // Told to go, but the connection isn't closed yet.
  messages?: number;  // On the host: passed on for the whole room since the match started.
}

interface Budget { messages: number; bytes: number; at: number }

const PLAYER_MESSAGES_PER_SECOND = 100;
const PHONE_MESSAGES_PER_SECOND = 10;
const BYTES_PER_SECOND = 256 * 1024;
const BURST_BYTES = 1024 * 1024;
const LONGEST_ROOM_MS = 24 * 3600 * 1000;
const WAIT_FOR_HOST_MS = 10 * 60 * 1000;
const TELL_LIST_EVERY_MS = 2000;
const MOST_BANNED = 32;

const encoder = new TextEncoder();

async function hash(key: string): Promise<string> {
  return [...new Uint8Array(await crypto.subtle.digest("SHA-256", encoder.encode(key)))].map((b) => b.toString(16).padStart(2, "0")).join("");
}

function goodbye(ws: WebSocket, phone: boolean, error: ErrorCode, hostBuild = 0): void {
  try {
    if (!phone) ws.send(errorMessage(error, hostBuild));
    ws.close(4000 + error);
  } catch {
    // Already gone.
  }
}

// A browser can't see why a connection was refused, so accept it, say why and close.
export function refuse(phone: boolean, error: ErrorCode, hostBuild = 0): Response {
  const [client, server] = Object.values(new WebSocketPair());
  server.accept();
  goodbye(server, phone, error, hostBuild);
  return new Response(null, { status: 101, webSocket: client });
}

export class Room extends DurableObject<RoomEnv> {
  private budgets = new Map<WebSocket, Budget>();
  private telling = false;      // The list, right now.
  private tellAgain = false;

  override async fetch(request: Request): Promise<Response> {
    const url = new URL(request.url);
    const action = url.pathname.split("/")[2];
    const phone = action === "phone";
    let name = "";
    let build = 0;
    if (!phone) {
      const digits = request.headers.get("X-Game-Build") ?? "";
      try {
        name = decodeURIComponent(request.headers.get("X-Player-Name") ?? "");
      } catch {
        return refuse(false, ErrorCode.BadMessage);
      }
      build = Number(digits);
      if (!isValidName(name, MAX_NAME) || !/^\d{1,10}$/.test(digits) || build > 0xffffffff)
        return refuse(false, ErrorCode.BadMessage);
    }

    const key = action === "create" ? request.headers.get("X-Room-Key") : null;
    if (key !== null && !/^[0-9a-f]{32}$/.test(key)) return refuse(false, ErrorCode.BadMessage);
    const keyHash = key === null ? undefined : await hash(key);

    // A room is small, so shutting out some neighbours of a banned player does little harm.
    const secret = networkKey(this.env);
    const network = secret && await networkOf(request, secret, this.ctx.id.name!, WIDE);
    let state = this.state();
    if (action === "create") {
      const max = Number(url.searchParams.get("max"));
      if (!Number.isInteger(max) || max < 2 || max > MAX_PLAYERS) return refuse(false, ErrorCode.BadMessage);
      if (url.searchParams.has("code")) {
        const known = state?.keyHash !== undefined && keyHash !== undefined &&
          crypto.subtle.timingSafeEqual(encoder.encode(state.keyHash), encoder.encode(keyHash));
        return known ? this.comeBack({ phone: false, id: HOST, name, network }, state!) : refuse(false, ErrorCode.NoSuchRoom);
      }
      if (state || this.leadsTo()) return new Response(null, { status: 409 });
      const features = url.searchParams.get("features");
      if (features !== null && !/^\d{1,3}$/.test(features)) return refuse(false, ErrorCode.BadMessage);
      state = { code: this.ctx.id.name!, build, maxPlayers: max, closesAt: Date.now() + LONGEST_ROOM_MS, features: Number(features) & (secret ? KNOWN_FEATURES : KNOWN_FEATURES & ~FEATURE_LIST), keyHash };
      const listNetworks: Member["listNetworks"] = secret && state.features & FEATURE_LIST
        ? [await networkOf(request, secret, "list", HOME), await networkOf(request, secret, "list", WIDE)] : undefined;
      this.save(state);
      await this.ctx.storage.setAlarm(state.closesAt);
      // Older games hang up on a message that they don't know, so only a game that asks gets this one.
      return this.enter({ phone: false, id: HOST, name, network, listNetworks }, state, features !== null);
    }
    if (action === "listed" && !state?.listing) {
      // The list shouldn't have it any more.
      if (state) this.tellList();
      else this.ctx.waitUntil(this.env.LIST.getByName("all").put(this.ctx.id.name!, null));
      return refuse(false, ErrorCode.NotListed);
    }
    if (!state) return refuse(phone, ErrorCode.NoSuchRoom);
    if (network && state.banned?.includes(network)) return refuse(phone, ErrorCode.Removed);
    if (!phone && state.build !== build) return refuse(false, ErrorCode.DifferentGame, state.build);
    // After a restart of the relay nobody is connected any more.
    if (!this.host() && !state.waiting) this.wait(state);
    if (action === "watch" && !state.phonesOnly) {
      const code = normalizeCode(decodeURIComponent(url.pathname.split("/")[3] ?? ""));
      if (!state.watching || code !== (state.watching === Watching.OwnCode ? state.watchCode : state.code)) return refuse(false, ErrorCode.NoWatchers);
      const here = new Set(this.watchers().map(([, m]) => m.id));
      for (let id = 0; id < MAX_WATCHERS; ++id)
        if (!here.has(id)) return this.enter({ phone: false, watcher: true, id, name, code, asking: state.watching === Watching.Ask || undefined }, state);
      return refuse(false, ErrorCode.RoomFull);
    }
    if (!phone && (state.match || state.phonesOnly)) return refuse(false, ErrorCode.RoomIsLocked);
    const taken = new Set((phone ? this.phones() : this.players()).map(([, m]) => m.id));
    for (let id = 0; id < (phone ? MAX_PHONES : state.maxPlayers); ++id)
      if (!taken.has(id)) return this.enter({ phone, id, name, network: phone ? undefined : network, code: action === "listed" ? "" : undefined }, state);
    return refuse(phone, ErrorCode.RoomFull);
  }

  override webSocketMessage(ws: WebSocket, data: string | ArrayBuffer): void {
    const member = this.member(ws);
    if (!member || member.left) return;
    const size = typeof data === "string" ? utf8Length(data) : data.byteLength;
    if (!this.withinBudget(ws, member, size)) return this.remove(ws, ErrorCode.TooMuchData);
    const fine = member.phone ? this.fromPhone(member, data, size)
      : typeof data !== "string" && this.fromPlayer(ws, member, new Uint8Array(data));
    if (!fine) this.remove(ws, ErrorCode.BadMessage);
  }

  // The game says goodbye with 1000. Anything else can be a lost connection.
  override webSocketClose(ws: WebSocket, code: number): void { this.remove(ws, undefined, code === 1000); }
  override webSocketError(ws: WebSocket): void { this.remove(ws); }
  override alarm(): void { this.leadsTo() ? this.ctx.waitUntil(this.leadNowhere()) : this.close(this.state()?.waiting ? ErrorCode.HostLeft : ErrorCode.TimedOut); }

  private fromPhone(member: Member, data: string | ArrayBuffer, size: number): boolean {
    if (typeof data !== "string" || size > MAX_FROM_PHONE || data.includes("\0")) return false;
    const host = this.host();
    if (host) this.send(host, message(Msg.FromPhone, member.id, encoder.encode(data)));
    return true;
  }

  private fromPlayer(ws: WebSocket, member: Member, bytes: Uint8Array): boolean {
    if (member.watcher) return false;
    const [type, to] = bytes;
    const body = bytes.subarray(2);
    if (type === Msg.Data) {
      if (bytes.length < 2 || body.length > MAX_DATA || (to !== EVERYONE && to >= MAX_PLAYERS)) return false;
      if (member.id !== HOST && to !== EVERYONE) return false;  // Or it could tell each player something else.
      const out = message(Msg.Data, member.id, body);
      if (to === EVERYONE) this.tellAll(out, ws);
      else for (const [other, m] of this.players()) if (other !== ws && to === m.id) this.send(other, out);
      this.count();
      return true;
    }
    if (member.id !== HOST) return false;
    switch (type) {
      case Msg.LockRoom: {
        const board = readString(bytes.subarray(1));
        if (board === undefined || !isValidName(board, MAX_BOARD_NAME)) return false;
        const state = this.state();
        if (!state || state.match) return true;
        state.match = { board, startedAt: Date.now(), players: this.players().length, dropped: 0 };
        this.save(state);
        ws.serializeAttachment({ ...member, messages: 0 } satisfies Member);
        this.tellAll(message(Msg.RoomLocked));
        this.tellList();
        return true;
      }
      case Msg.UnlockRoom: {
        if (bytes.length !== 1) return false;
        const state = this.state();
        if (!state?.match) return true;
        this.record(state, true);
        delete state.match;
        this.save(state);
        this.tellAll(message(Msg.RoomUnlocked));
        this.tellList();
        return true;
      }
      case Msg.RemovePlayer:
        if (bytes.length !== 2 || to === HOST || to >= MAX_PLAYERS) return false;
        for (const [other, m] of this.players()) if (m.id === to) this.remove(other, ErrorCode.Removed);
        return true;
      // Unlike RemovePlayer, which the game also uses by itself, this keeps them out until the room closes.
      case Msg.BanPlayer: {
        if (bytes.length !== 2 || to === HOST || to >= MAX_PLAYERS) return false;
        const state = this.state();
        for (const [other, m] of this.players()) {
          if (m.id !== to || !state) continue;
          if (m.network) {
            state.banned = [...(state.banned ?? []), m.network].slice(-MOST_BANNED);
            this.save(state);
          }
          this.remove(other, ErrorCode.Removed);
        }
        return true;
      }
      case Msg.ListRoom: {
        const state = this.state();
        if (bytes[1] === 0 && bytes.length === 2) {
          if (state?.listing) {
            delete state.listing;
            this.save(state);
          }
          this.send(ws, message(Msg.Listed, ListState.Off));
        } else {
          const listing = bytes[1] === 1 ? readListing(body) : undefined;
          if (!listing) return false;
          const texts = [listing.title, listing.description, listing.board];
          // A custom board's name can have any number in it.
          if (texts.some((text) => isOffensive(text) || hasOddCharacters(text)) ||
              hasContact(listing.title) || hasContact(listing.description) || hasContact(listing.board, false)) {
            this.send(ws, message(Msg.Listed, ListState.BadWords));
            return true;
          }
          if (state) {
            state.listing = listing;
            this.save(state);
          }
        }
        this.tellList();
        return true;
      }
      case Msg.ToPhone: {
        const text = readText(body);
        if (bytes.length < 2 || text === undefined || text.includes("\0") || body.length > MAX_TO_PHONE || (to !== EVERYONE && to >= MAX_PHONES)) return false;
        for (const [phone, m] of this.phones()) if (to === EVERYONE || to === m.id) this.send(phone, text);
        return true;
      }
      case Msg.AllowWatchers: {
        if (bytes.length !== 2 || Watching[to] === undefined) return false;
        const state = this.state();
        if (!state) return true;
        state.watching = to;
        this.save(state);
        if (!state.watching) for (const [watcher] of this.watchers()) this.remove(watcher, ErrorCode.NoWatchers);
        if (state.watching === Watching.OwnCode) this.ctx.waitUntil(this.ctx.blockConcurrencyWhile(() => this.tellWatchCode()));
        return true;
      }
      case Msg.LetWatcherIn:
        if (bytes.length !== 2 || to >= MAX_WATCHERS) return false;
        for (const [watcher, m] of this.watchers()) if (m.id === to && m.asking) {
          const state = this.state();
          watcher.serializeAttachment({ ...m, asking: undefined } satisfies Member);
          if (state) this.tellWhoIsHere(watcher, m, state);
        }
        return true;
      case Msg.RemoveWatcher:
        if (bytes.length !== 2 || to >= MAX_WATCHERS) return false;
        for (const [watcher, m] of this.watchers()) if (m.id === to) this.remove(watcher, ErrorCode.Removed);
        return true;
      case Msg.ToWatcher:
        if (bytes.length < 2 || body.length > MAX_DATA || to >= MAX_WATCHERS) return false;
        for (const [watcher, m] of this.watchers()) if (m.id === to && !m.asking) this.send(watcher, message(Msg.Data, HOST, body));
        return true;
      default:
        return false;
    }
  }

  // What the public list should show of this room, or null.
  private forList(state = this.state()): ListedRoom | null {
    if (!state?.listing || state.match || state.waiting || state.phonesOnly) return null;
    const host = this.host();
    const networks = host && this.member(host)?.listNetworks;
    if (!networks) return null;
    const players = this.players().sort(([, a], [, b]) => a.id - b.id).map(([, m]) => isOffensive(m.name) || hasOddCharacters(m.name) || hasContact(m.name) ? "Player" : m.name);
    if (players.length >= state.maxPlayers) return null;
    return { ...state.listing, build: state.build, maxPlayers: state.maxPlayers, players, network: networks[0], wide: networks[1] };
  }

  // For the list, which asks now and then.
  isListed(): boolean { return this.forList() !== null; }

  // Each call costs a request, so changes that follow each other quickly go together. One at a time, or an older one
  // could arrive last.
  private tellList(): void {
    const state = this.stored();
    if (!state?.listing && !state?.onList) return;
    this.tellAgain = true;
    if (!this.telling) this.ctx.waitUntil(this.keepTelling());
  }
  private async keepTelling(): Promise<void> {
    this.telling = true;
    try {
      while (this.tellAgain) {
        this.tellAgain = false;
        const state = this.stored();
        const room = this.forList(state);
        if (state && (room || state.onList)) {
          state.onList = room !== null;
          this.save(state);
        }
        const result = await this.env.LIST.getByName("all").put(this.ctx.id.name!, room);
        const host = this.host();
        // A full room or a running match isn't in the list, but that is no news for the host.
        if (room && host) this.send(host, message(Msg.Listed, result));
        if (this.tellAgain || this.host()) await new Promise((resolve) => setTimeout(resolve, TELL_LIST_EVERY_MS));
      }
    } finally {
      this.telling = false;
    }
  }

  private enter(member: Member, state: State, tellFeatures = false): Response {
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server);
    server.serializeAttachment(member);
    if (member.phone) {
      const host = this.host();
      if (host) this.send(host, message(Msg.PhoneJoined, member.id));
    } else if (member.asking) {
      this.send(server, message(Msg.WaitForHost));
      const host = this.host();
      if (host) this.send(host, message(Msg.WatcherAsks, member.id, member.name));
    } else {
      this.tellWhoIsHere(server, member, state, tellFeatures);
      if (!member.watcher) this.tellList();
    }
    return new Response(null, { status: 101, webSocket: client });
  }

  // First of all to the one who enters, and then about them.
  private tellWhoIsHere(ws: WebSocket, member: Member, state: State, tellFeatures = false): void {
    const others = this.players().filter(([other]) => other !== ws);
    const list = others.flatMap(([, m]) => [m.id, m.name]);
    this.send(ws, message(Msg.RoomJoined, member.code ?? state.code, member.id, state.maxPlayers, others.length, ...list));
    if (tellFeatures) this.send(ws, message(Msg.Features, state.features));
    const host = this.host();
    if (!member.watcher) this.tellAll(message(Msg.PlayerJoined, member.id, member.name), ws);
    else if (host) this.send(host, message(Msg.WatcherJoined, member.id, member.name));
  }

  // The room at the code for watching only knows where to go.
  leadsTo(): string | undefined { return this.ctx.storage.kv.get<string>("leadsTo"); }
  async leadTo(code: string, until: number): Promise<boolean> {
    if (this.stored() || this.leadsTo()) return false;
    this.ctx.storage.kv.put("leadsTo", code);
    await this.ctx.storage.setAlarm(until);
    return true;
  }
  async leadNowhere(): Promise<void> { await this.ctx.storage.deleteAll(); }

  private async tellWatchCode(): Promise<void> {
    const state = this.state();
    if (!state) return;
    while (!state.watchCode) {
      const code = randomCode();
      if (code !== state.code && await this.env.ROOMS.getByName(code).leadTo(state.code, state.closesAt)) state.watchCode = code;
    }
    this.save(state);
    const host = this.host();
    if (host) this.send(host, message(Msg.WatchCode, state.watchCode));
  }

  // Phones wait for a host with a key, and players don't. The alarm wakes the room, so waiting costs nothing.
  private wait(state: State): void {
    delete state.match;
    state.waiting = state.phonesOnly = true;
    this.save(state);
    this.ctx.waitUntil(this.ctx.storage.setAlarm(Math.min(Date.now() + WAIT_FOR_HOST_MS, state.closesAt)));
    this.sendAway([...this.players(), ...this.watchers()], ErrorCode.HostLeft);
    this.sendAway(this.phones(), ErrorCode.HostAway);
    this.tellList();
  }

  // The old connection may not have ended yet, for all we know.
  private comeBack(member: Member, state: State): Response {
    const old = this.host();
    if (old) {
      this.record(state, false);
      this.sendAway([[old, this.member(old)!]], ErrorCode.TimedOut);
    }
    this.sendAway([...this.players(), ...this.watchers()], ErrorCode.HostLeft);
    delete state.match;
    delete state.waiting;
    delete state.watching;
    state.phonesOnly = true;
    this.save(state);
    this.ctx.waitUntil(this.ctx.storage.setAlarm(state.closesAt));
    const response = this.enter(member, state);
    for (const [, phone] of this.phones()) this.send(this.host()!, message(Msg.PhoneJoined, phone.id));
    return response;
  }

  private sendAway(members: [WebSocket, Member][], error: ErrorCode): void {
    for (const [ws, member] of members) {
      ws.serializeAttachment({ ...member, left: true } satisfies Member);
      this.budgets.delete(ws);
      goodbye(ws, member.phone, error);
    }
  }

  // Without an error, the connection is already closed.
  private remove(ws: WebSocket, error?: ErrorCode, saidGoodbye = false): void {
    const member = this.member(ws);
    if (!member || member.left) return;
    if (!member.phone && !member.watcher && member.id === HOST) this.record(this.state(), false);
    ws.serializeAttachment({ ...member, left: true } satisfies Member);
    this.budgets.delete(ws);
    if (error) goodbye(ws, member.phone, error);
    if (member.phone || member.watcher) {
      const host = this.host();
      if (host) this.send(host, message(member.phone ? Msg.PhoneLeft : Msg.WatcherLeft, member.id));
      return;
    }
    const state = this.stored();
    // The host leaving ends the match for everyone, as in the original game.
    if (member.id === HOST) return state?.keyHash && !saidGoodbye ? this.wait(state) : this.close(ErrorCode.HostLeft);
    if (state?.match) {
      state.match.dropped++;
      this.save(state);
    }
    this.tellAll(message(Msg.PlayerLeft, member.id));
    this.tellList();
  }

  private close(error: ErrorCode): void {
    this.sendAway(this.members(), error);
    this.budgets.clear();
    const watchCode = this.stored()?.watchCode;
    if (watchCode) this.ctx.waitUntil(this.env.ROOMS.getByName(watchCode).leadNowhere());
    this.tellList();
    this.ctx.waitUntil(this.ctx.storage.deleteAll());
  }

  // Counts only: no names, codes or addresses. Read with the queries in README.md.
  private record(state: State | undefined, finished: boolean): void {
    if (!state?.match) return;
    const { board, startedAt, players, dropped } = state.match;
    const host = this.host();
    const point = {
      indexes: ["match"],
      blobs: [board],
      doubles: [players, Math.round((Date.now() - startedAt) / 1000), dropped, (host && this.member(host)?.messages) || 0, finished ? 1 : 0],
    };
    this.env.STATS?.writeDataPoint(point);
    if (this.env.PRINT_STATS) console.log(`usage ${JSON.stringify(point)}`);
  }

  private count(): void {
    const host = this.host();
    const member = host && this.member(host);
    if (member?.messages !== undefined) host!.serializeAttachment({ ...member, messages: member.messages + 1 } satisfies Member);
  }

  private withinBudget(ws: WebSocket, member: Member, size: number): boolean {
    const rate = member.phone ? PHONE_MESSAGES_PER_SECOND : PLAYER_MESSAGES_PER_SECOND;
    const now = Date.now();
    const old = this.budgets.get(ws) ?? { messages: rate * 4, bytes: BURST_BYTES, at: now };
    const seconds = (now - old.at) / 1000;
    const budget = {
      messages: Math.min(old.messages + seconds * rate, rate * 4) - 1,
      bytes: Math.min(old.bytes + seconds * BYTES_PER_SECOND, BURST_BYTES) - size,
      at: now,
    };
    this.budgets.set(ws, budget);
    return budget.messages >= 0 && budget.bytes >= 0;
  }

  // A room without its host is left over from a restart, and is as good as gone, unless the host can come back.
  private state(): State | undefined {
    const state = this.stored();
    return state?.keyHash || this.host() ? state : undefined;
  }
  private stored(): State | undefined { return this.ctx.storage.kv.get<State>("room"); }
  private save(state: State): void { this.ctx.storage.kv.put("room", state); }

  private member(ws: WebSocket): Member | null { return ws.deserializeAttachment(); }
  private members(): [WebSocket, Member][] {
    return this.ctx.getWebSockets().map((ws): [WebSocket, Member | null] => [ws, this.member(ws)])
      .filter((entry): entry is [WebSocket, Member] => entry[1] !== null && !entry[1].left);
  }
  private players() { return this.members().filter(([, m]) => !m.phone && !m.watcher); }
  private watchers() { return this.members().filter(([, m]) => m.watcher); }
  private phones() { return this.members().filter(([, m]) => m.phone); }
  private host(): WebSocket | undefined { return this.players().find(([, m]) => m.id === HOST)?.[0]; }
  // The players and whoever watches them, except one.
  private tellAll(out: Uint8Array, except?: WebSocket): void {
    for (const [ws, m] of this.members()) if (!m.phone && !m.asking && ws !== except) this.send(ws, out);
  }
  private send(ws: WebSocket, out: Uint8Array | string): void {
    try {
      ws.send(out);
    } catch {
      // It is closing; webSocketClose follows.
    }
  }
}
