# Archipelago (experimental)

[Archipelago](https://archipelago.gg) mixes the items of several games and players. The world for this game (`sly4.apworld`) is a separate
download, and its **Sly 4 Client** does the work: it connects to the server, reads and changes the running game, and is where the server's
address and your name are typed. The port shows what the client tells it: messages ("You sent 100 Coins to Nic") and a tracker.

It is off at first. Turn it on in the game under Options, PC, Archipelago, in RecompLauncher, or in `settings.ini` (`Archipelago/mode`):
`all` shows every message and the tracker, `mine` only the messages about you, `tracker` no messages. Messages come at once. The tracker is the
item **Archipelago** in the pause menu, which is there from the next start. Cross or Return turns to the next page, Circle or Escape closes it.

In the tracker a full square is a check you have found, a frame one that is open to you now, a dash one that is still locked.

**State:** the messages and the tracker work in the running game (title, Paris), fed by a script. The client was tested with a real Archipelago server and a
stand-in for the game's memory. The two have not been played together yet. In the pause menu the extra item makes Quit Game touch the frame.

## How the client talks to the game

The port opens the named pipe `\\.\pipe\Sly4Recomp.Archipelago` while the setting is on. Only programs on the same PC can write to it, one at a
time, and the port never answers. What comes in is only shown: it can't change the game. Each line is UTF-8, ends with a line feed and has
its fields parted by tabs. Longer than 2048 bytes, unknown or damaged lines are left out.

| Line | Meaning |
|---|---|
| `HELLO` version | First of all; version is `1`. With another one the port says that the client does not fit |
| `ALIVE` | Nothing; the client finds out with it that the game has gone |
| `STATUS` text | The state of the connection: on top of the tracker, and a message when it changes |
| `MESSAGE` kind text | kind `other` is left out with `mine`; any other kind is about the player |
| `TRACKER` | A new tracker begins; it counts as a whole at `END` |
| `NOTE` text | A line under the status, such as the goal |
| `SECTION` name note | A group of checks, with a page of its own |
| `CHECK` state name | In the last section: 0 locked, 1 open, 2 found |
| `ITEM` count colour name | An item received |
| `END` | The tracker is complete |

Colours are a byte in a text (and the number in `ITEM`): 1 plain, 2 you, 3 another player, 4 progression, 5 useful, 6 filler, 7 trap.

Code: `port/ap_feed.cpp` (the lines, no Windows), `port/archipelago.cpp` (the pipe), `port/ap_view.cpp` (the drawing), `port/menus.cpp` (setting
and pause menu). Tests: `port\tests\build_ap_feed_test.bat`, `build_ap_view_test.bat`.

## Not there yet

- Typing the address and name in the game. The whole client would have to be part of the port: the server's protocol over an encrypted
  connection, and the seed's rules that the Python client has now.
- Archipelago's symbol in place of clue bottles. The seed counts bottles in a chapter and has no check for one certain bottle, and where the game
  keeps a bottle's model has not been looked up. The logo is by Krista Corkos and Christopher Wilson, CC BY-NC 4.0.
