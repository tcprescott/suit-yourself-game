# The .frb format

All numbers are big-endian. Sources are marked:

- **[G]** read from the game's own code (USA disc ST7E01, rev 0; addresses are in
  its `main.dol`)
- **[C]** from the community's tools: Fortune Avenue, CSMM and `frb.py`
- **[F]** reported by [FortuneStreetFixes](https://github.com/BoIitos/FortuneStreetFixes),
  a set of community fixes; not checked by us
- **[D]** true of all 78 boards on the disc and all 1,485 community files

## File header, 0x00

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | `I4DT` |
| 0x04 | 4 | Size of the game data, 0x40 + 0x20 × squares. The game copies this many bytes [G 0x8007E098] |
| 0x08 | 8 | Unused. Zero on the disc; some community files have leftover bytes |

## Settings, 0x10

| Offset | Size | Field |
|---|---|---|
| 0x10 | 4 | `I4DT` |
| 0x14 | 4 | 0x20 |
| 0x18 | 8 | Zero [D] |
| 0x20 | 2 | Starting cash |
| 0x22 | 2 | Target amount |
| 0x24 | 2 | Base salary |
| 0x26 | 2 | Salary increase per level |
| 0x28 | 2 | Highest dice roll |
| 0x2A | 2 | Looping: 0 none, 1 both ways, 2 vertical |
| 0x2C | 4 | Editor data version, 0 to 3 [C]. Zero on the disc |

The game reads the amounts as signed, so values above 32767 turn negative
[G 0x8007E0E8]. It takes them from the first layout only.

## Squares, 0x30

| Offset | Size | Field |
|---|---|---|
| 0x30 | 4 | `I4PL` |
| 0x34 | 4 | 0x10 + 0x20 × squares |
| 0x38 | 4 | Zero [D] |
| 0x3C | 2 | Number of squares |
| 0x3E | 2 | Zero [D] |
| 0x40 | 0x20 each | The squares |

Each square:

| Offset | Size | Field |
|---|---|---|
| 0x00 | 2 | Type. The game keeps only the low byte [G 0x8008ECA8] |
| 0x02 | 2 | X, signed. Neighbors are 64 apart |
| 0x04 | 2 | Y, signed |
| 0x06 | 2 | Zero [D] |
| 0x08 | 16 | 4 waypoints: arriving-from square, then 3 destinations. 0xFF means none |
| 0x18 | 1 | Depends on the type, see below |
| 0x19 | 1 | Lift mode. 1 keeps a lift from switching off [C]. Often 0xFF on the disc |
| 0x1A | 2 | Shop value |
| 0x1C | 2 | Shop price |
| 0x1E | 1 | Unused. Holds leftover bytes in many files, including on the disc |
| 0x1F | 1 | Shop model |

The byte at 0x18:

| Type | Meaning |
|---|---|
| Property, vacant plot | District, from 0 |
| Back street, lift, Magmalice, one-way alley door | Destination square |
| Switch | How many layouts it cycles through, see below |
| Event (community addition) | Venture card, 1 to 128 [C] |

Vacant plots always count as value 200 and price 0 [G 0x8008EE3C].

## Editor data, after the squares [C]

The game never copies this part. Later versions add to earlier ones.

| Version | Size | Field |
|---|---|---|
| 1+ | 8 per square | Allowed turns for auto-path. Bit = from × 8 + to |
| 2+ | 2 | Auto-path range |
| 2+ | 2 | Straight line tolerance |
| 3+ | 1 | Advanced auto-path on or off |

## Limits in the original game

| Limit | Why |
|---|---|
| 87 squares | The minimap crashes from 88, and quick saves only fit 87 [F]. The board data itself holds 128 [G 0x8007DDF8]. Fortune Avenue stops at 86 |
| 12 districts | Fixed array [G 0x8007DDCC] |
| 3 to 8 shops per district | Two tables have rows for 3 to 8 shops only [G 0x800923CC], and the shop list holds 8 [G 0x80091FE8]. The district screen leaves out a 7th shop and crashes on an 8th [F]. Fortune Avenue stops at 7. CSMM allows 1 and 2 |
| 4 different destinations per square | The walking code collects them in a list of 4 [G 0x8008FF50] |
| 4 layouts, 0x4000 bytes together | Fixed arrays [G 0x8007DDA4, 0x8007DFD8]. CSMM raises both |
| Same number of squares in every layout | A switch updates as many squares as the first layout has [G 0x8007F0E8] |
| Dice 4 to 9 | The community schema says others are known to crash [C] |

Easy rules turn districts off [G 0x8007E238, 0x8008ECEC], so the district limits
don't apply. Some Easy boards on the disc have 30 shops in "district 0".

## Switches

A switch moves to layout (current + 1) mod N. In the original game N is 4 if the
switch's number is 4, and 2 for any other number [G 0x8007F0CC, 0x8007F554].
CSMM changes this so that N is the number itself, or 2 if the number is 0 [C].

So the same file can behave differently: the disc's own Colossus board has a
number of 255, which means 2 in the original game but 255 with CSMM's change.
