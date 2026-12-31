# CardChess

Chess for the **M5Stack Cardputer**: play against the bot, or two players on the same device.

## Features
- Three bot levels (Easy, Medium, Hard), playing as White or Black
- Two-player mode
- Chess clock (1 to 30 minutes, with optional increment) or no clock
- Full rules: castling, en passant, promotion, stalemate and draws
- Adjustable beep volume and screen rotation

## Installation
Download `CardChess.ino.bin` from **Releases**.

- **M5Launcher:** copy the file to the microSD card and install it from the Launcher.
- **USB:** flash `CardChess.ino.merged.bin` at address `0x0` (replaces the current firmware).

Tested on Cardputer v1.1.

## Controls
| Key | Action |
|---|---|
| `;` `.` `,` `/` | move the cursor / navigate the menu |
| Enter | select or confirm |
| `e2`, `e4` | or type the coordinates |
| `m` | menu (pauses the clock) |
| `u` | undo (only with no clock) |
| `r` | rotate the screen |
| `q` `r` `b` `n` | choose the promotion piece |

## Building
Every change is built automatically by GitHub Actions.
You can also use the Arduino IDE with the `M5Cardputer` library.
