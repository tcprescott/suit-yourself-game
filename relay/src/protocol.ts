// The messages between the game and the relay: ../../libs/netplay/docs/PROTOCOL.md.

export const VERSION = 2;
export const MAX_PLAYERS = 4;
export const MAX_PHONES = 8;
export const MAX_WATCHERS = 8;
export const MAX_DATA = 64 * 1024;
export const MAX_NAME = 32;
export const MAX_BOARD_NAME = 64;
export const MAX_FROM_PHONE = 2 * 1024;
export const MAX_TO_PHONE = 16 * 1024;
export const MAX_TITLE = 64;
export const MAX_DESCRIPTION = 160;
export const HOST = 0;
export const EVERYONE = 0xff;
const CODE_ALPHABET = "23456789ABCDEFGHJKMNPQRSTVWXYZ";
const CODE_LENGTH = 6;

export enum Msg {
  LockRoom = 4,
  UnlockRoom = 5,
  RemovePlayer = 6,
  ToPhone = 7,
  ListRoom = 8,
  BanPlayer = 9,
  AllowWatchers = 10,
  RemoveWatcher = 11,
  ToWatcher = 12,
  LetWatcherIn = 15,
  Data = 16,
  RoomJoined = 33,
  PlayerJoined = 34,
  PlayerLeft = 35,
  RoomLocked = 36,
  RoomUnlocked = 37,
  Error = 38,
  PhoneJoined = 39,
  PhoneLeft = 40,
  FromPhone = 41,
  Features = 42,
  RoomList = 43,
  Listed = 44,
  WatcherJoined = 45,
  WatcherLeft = 46,
  WatchCode = 49,
  WaitForHost = 50,
  WatcherAsks = 51,
}

// Who may watch, as in AllowWatchers.
export enum Watching { Nobody, RoomCode, OwnCode, Ask }

export enum ErrorCode {
  BadMessage = 1,
  WrongVersion = 2,
  NoSuchRoom = 3,
  RoomFull = 4,
  RoomIsLocked = 5,
  DifferentGame = 6,
  TooManyTries = 8,
  TooMuchData = 9,
  TimedOut = 10,
  HostLeft = 11,
  Removed = 12,
  HostAway = 13,
  NotListed = 14,
  NoWatchers = 16,
}

// What became of a host's wish to have its room in the public list.
export enum ListState {
  Off = 0,
  On = 1,
  ListFull = 2,
  TooManyRooms = 3,  // From the same network.
  BadWords = 4,
}

export enum BoardKind {
  Undecided = 0,
  Original = 1,
  Custom = 2,
}

// What the host says about its room.
export interface Listing {
  title: string;
  description: string;
  boardKind: BoardKind;
  board: string;
  mods: number;
  seconds: number;  // For a decision, or 0.
}

// What a relay can do beyond the first version 2. A bit for each.
export const FEATURE_LIST = 1;
export const FEATURE_WATCH = 2;  // A match.
export const KNOWN_FEATURES = FEATURE_LIST | FEATURE_WATCH;

const encoder = new TextEncoder();
const strictDecoder = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true });

export function randomCode(): string {
  let code = "";
  // Throws away the few values that would make some letters more likely.
  while (code.length < CODE_LENGTH) {
    const value = crypto.getRandomValues(new Uint8Array(1))[0];
    if (value < 256 - (256 % CODE_ALPHABET.length)) code += CODE_ALPHABET[value % CODE_ALPHABET.length];
  }
  return code;
}

// Upper-cases a typed room code and drops spaces and dashes. Undefined if no room can have it.
export function normalizeCode(typed: string): string | undefined {
  const code = typed.replace(/[ -]/g, "").toUpperCase();
  return code.length === CODE_LENGTH && [...code].every((c) => CODE_ALPHABET.includes(c)) ? code : undefined;
}

export function utf8Length(text: string): number {
  return encoder.encode(text).length;
}

export function isValidName(name: string, most: number): boolean {
  return name !== "" && utf8Length(name) <= most && !/[\u0000-\u001f\u007f-\u009f]/.test(name);
}

type Part = number | string | Uint8Array;

// Numbers are single bytes, strings carry their length in one byte.
export function message(type: Msg, ...parts: Part[]): Uint8Array<ArrayBuffer> {
  const chunks = parts.map((part) => {
    if (typeof part === "number") return Uint8Array.of(part);
    if (typeof part !== "string") return part;
    const bytes = encoder.encode(part);
    return Uint8Array.of(bytes.length, ...bytes);
  });
  const out = new Uint8Array(1 + chunks.reduce((sum, c) => sum + c.length, 0));
  out[0] = type;
  let at = 1;
  for (const chunk of chunks) {
    out.set(chunk, at);
    at += chunk.length;
  }
  return out;
}

export function errorMessage(error: ErrorCode, hostBuild = 0): Uint8Array<ArrayBuffer> {
  const build = new Uint8Array(4);
  new DataView(build.buffer).setUint32(0, hostBuild);
  return message(Msg.Error, error, build);
}

// Undefined if the bytes aren't exactly one valid string.
export function readString(bytes: Uint8Array): string | undefined {
  if (bytes.length === 0 || bytes.length !== 1 + bytes[0]) return undefined;
  return readText(bytes.subarray(1));
}

// Undefined unless the bytes are exactly a listing.
export function readListing(bytes: Uint8Array): Listing | undefined {
  let at = 0;
  const string = (most: number, mayBeEmpty: boolean): string | undefined => {
    const end = at + 1 + bytes[at];
    const text = readString(bytes.subarray(at, end));
    at = end;
    return text !== undefined && ((mayBeEmpty && text === "") || isValidName(text, most)) ? text : undefined;
  };
  const title = string(MAX_TITLE, false), description = string(MAX_DESCRIPTION, true);
  const boardKind = bytes[at++];
  const board = string(MAX_BOARD_NAME, true);
  if (title === undefined || description === undefined || board === undefined || bytes.length !== at + 3 || boardKind > BoardKind.Custom) return undefined;
  return { title, description, boardKind, board, mods: bytes[at], seconds: bytes[at + 1] << 8 | bytes[at + 2] };
}

export function u16(value: number): Uint8Array {
  return Uint8Array.of(value >> 8, value);
}

export function readText(bytes: Uint8Array): string | undefined {
  try {
    return strictDecoder.decode(bytes);
  } catch {
    return undefined;
  }
}
