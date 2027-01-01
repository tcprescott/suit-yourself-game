// The public list of rooms: one object for the whole relay. Rooms tell it about themselves, and it tells every game
// that has the list open. Those connections cost nothing while the list stays the same.
//
// A room can end without a word, as when the relay is updated. So the list asks its rooms now and then.
import { DurableObject } from "cloudflare:workers";
import { HOME, networkKey, networkOf, WIDE } from "./network";
import { refuse, type RoomEnv } from "./room";
import { ErrorCode, type Listing, ListState, message, Msg, randomCode, u16 } from "./protocol";

export interface ListedRoom extends Listing {
  build: number;
  maxPlayers: number;
  players: string[];
  network: string;  // Of the host: its home, and the wider one that it could have to itself.
  wide: string;
}

interface Entry extends ListedRoom {
  id: string;     // By which others join. The room's code stays secret, so the room can go private again.
  since: number;
  failed?: number;  // How often in a row the room couldn't be asked.
}

const MOST_ROOMS = 100;
const ROOMS_PER_NETWORK = 2, ROOMS_PER_WIDE_NETWORK = 8;
const MOST_READERS = 2000;
const READERS_PER_NETWORK = 8, READERS_PER_WIDE_NETWORK = 40;
const TELL_EVERY_MS = 1000, TELL_EVERY_MS_PER_READER = 10;  // 20 seconds with 2,000 readers.
const ASK_EVERY_MS = 5 * 60 * 1000;
const MOST_FAILURES = 3;

interface Reader { build: number; network: string; wide: string }

export class RoomList extends DurableObject<RoomEnv> {
  private entries: Map<string, Entry>;  // By room code.
  private timer: ReturnType<typeof setTimeout> | undefined;

  constructor(ctx: DurableObjectState, env: RoomEnv) {
    super(ctx, env);
    this.entries = new Map(ctx.storage.kv.list<Entry>());
  }

  // Somebody opens the list.
  override async fetch(request: Request): Promise<Response> {
    const digits = request.headers.get("X-Game-Build") ?? "";
    if (!/^\d{1,10}$/.test(digits) || Number(digits) > 0xffffffff) return refuse(false, ErrorCode.BadMessage);
    const key = networkKey(this.env);
    if (!key) return refuse(false, ErrorCode.BadMessage);
    const reader: Reader = { build: Number(digits), network: await networkOf(request, key, "list", HOME), wide: await networkOf(request, key, "list", WIDE) };
    const all = this.ctx.getWebSockets();
    if (all.length >= MOST_READERS || this.isCrowded(reader, all.map((ws) => this.reader(ws)), READERS_PER_NETWORK, READERS_PER_WIDE_NETWORK))
      return refuse(false, ErrorCode.TooManyTries);
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server);
    server.serializeAttachment(reader);
    server.send(this.listFor(reader.build));
    return new Response(null, { status: 101, webSocket: client });
  }

  override webSocketMessage(ws: WebSocket): void { ws.close(4000 + ErrorCode.BadMessage); }

  // For a room: what it is now, or null when nobody can join it.
  async put(code: string, room: ListedRoom | null): Promise<ListState> {
    const old = this.entries.get(code);
    if (!room) {
      if (old) this.drop(code);
      return ListState.Off;
    }
    if (!old) {
      if (this.entries.size >= MOST_ROOMS) return ListState.ListFull;
      if (this.isCrowded(room, [...this.entries.values()], ROOMS_PER_NETWORK, ROOMS_PER_WIDE_NETWORK)) return ListState.TooManyRooms;
    }
    const entry: Entry = { ...room, id: old?.id ?? randomCode() + randomCode(), since: old?.since ?? Date.now() };
    // Nothing new for the readers.
    if (old && JSON.stringify({ ...old, failed: undefined }) === JSON.stringify(entry)) return ListState.On;
    this.entries.set(code, entry);
    this.ctx.storage.kv.put(code, entry);
    if (!old && (await this.ctx.storage.getAlarm()) === null) await this.ctx.storage.setAlarm(Date.now() + ASK_EVERY_MS);
    this.changed();
    return ListState.On;
  }

  codeOf(id: string): string | undefined {
    for (const [code, entry] of this.entries) if (entry.id === id) return code;
    return undefined;
  }

  override async alarm(): Promise<void> {
    if (!this.entries.size) return;
    // First, so that nothing below can end the asking.
    await this.ctx.storage.setAlarm(Date.now() + ASK_EVERY_MS);
    await Promise.all([...this.entries.keys()].map(async (code) => {
      let listed = false, failed = 0;
      try {
        listed = await this.env.ROOMS.getByName(code).isListed();
      } catch {
        // Perhaps only for a moment.
        failed = (this.entries.get(code)?.failed ?? 0) + 1;
      }
      const entry = this.entries.get(code);
      if (!entry) return;
      if (!listed && (failed === 0 || failed >= MOST_FAILURES)) return this.drop(code);
      if ((entry.failed ?? 0) === failed) return;
      entry.failed = failed || undefined;
      this.ctx.storage.kv.put(code, entry);
    }));
  }

  private drop(code: string): void {
    this.entries.delete(code);
    this.ctx.storage.kv.delete(code);
    this.changed();
  }

  // Fewer times when there are many to tell, or one host could keep the list sending.
  private changed(): void {
    this.timer ??= setTimeout(() => {
      this.timer = undefined;
      const lists = new Map<number, Uint8Array>();
      for (const ws of this.ctx.getWebSockets()) {
        const build = this.reader(ws)?.build;
        if (build === undefined) continue;
        if (!lists.has(build)) lists.set(build, this.listFor(build));
        try {
          ws.send(lists.get(build)!);
        } catch {
          // It is closing.
        }
      }
    }, Math.max(TELL_EVERY_MS, this.ctx.getWebSockets().length * TELL_EVERY_MS_PER_READER));
  }

  // Newest first. Games of another version can't join, so those rooms are only counted.
  private listFor(build: number): Uint8Array {
    const all = [...this.entries.values()].sort((a, b) => b.since - a.since);
    const rooms = all.filter((e) => e.build === build);
    const parts = rooms.flatMap((e) => [
      e.id, 0, e.players.length, e.maxPlayers, u16(Math.min(0xffff, Math.floor((Date.now() - e.since) / 60_000))), e.title, e.description,
      e.boardKind, e.board, e.mods, u16(e.seconds), ...e.players,
    ]);
    return message(Msg.RoomList, all.filter((e) => e.build < build).length, all.filter((e) => e.build > build).length, rooms.length, ...parts);
  }

  private reader(ws: WebSocket): Reader | null { return ws.deserializeAttachment(); }
  private isCrowded(who: { network: string; wide: string }, others: ({ network: string; wide: string } | null)[], most: number, mostWide: number): boolean {
    if (this.env.ONE_NETWORK) return false;  // All tests come from one address.
    return others.filter((o) => o?.network === who.network).length >= most || others.filter((o) => o?.wide === who.wide).length >= mostWide;
  }
}
