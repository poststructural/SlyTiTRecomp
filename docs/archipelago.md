# Archipelago (experimental)

[Archipelago](https://archipelago.gg) mixes the items of several games and players. The world for this game (`sly4.apworld`) is a separate
download for whoever makes the seed. To play, the game is enough:

1. In the game choose Options, PC, Archipelago and press Cross or Return. Type the server's address and your player name, then Connect.
   A controller gets letters on the screen. Ctrl+V pastes.
2. Start a New Game. It then belongs to the seed. To skip Paris: pause, Return to Hideout, R1 until the van, Time Travel.

The game connects by itself at the next start until you choose Disconnect. A room with a password asks for it each time: it is not stored. If
the server goes away, play on: what you find is sent later. After a new start, wait for "Connected" before you play: without a connection since the
start, the game follows its own story.

Left and right on the same row choose the messages (`Archipelago/mode` in `settings.ini`): `all`, `mine` only those about you, `tracker` none, `off`
switches Archipelago off and disconnects. The tracker is the item **Archipelago** in the pause menu, which is there from the next start after
switching on. Cross or Return turns to the next page, Circle or Escape closes it.

The world's own **Sly 4 Client** still works in place of this. Use one of the two: while both are connected, the game's own connection waits.

In the tracker a full square is a check you have found, a frame one that is open to you now, a dash one that is still locked.

**State:** new and experimental. In the pause menu the extra item makes Quit Game touch the frame.

## Inside

`port/ap_socket.cpp` is the connection (Windows' own WebSocket, nothing to install), `ap_session.cpp` the server's messages, `ap_world.cpp` the seed's
rules: the same as the world's `connection.py`, with names and numbers from `ap_catalog.inc` (made by `port/tools/ap_catalog.py` from the
world). `ap_link.cpp` is the thread that runs them, `ap_form.cpp` and `ap_page.cpp` the page to type on. The login and the lists of names are in the folder
`archipelago` beside `settings.ini`. Test: `port\tests\build_ap_link_test.bat`, against a server on the PC.

## How the separate client talks to the game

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

- Archipelago's symbol in place of clue bottles. The seed counts bottles in a chapter and has no check for one certain bottle, and where the game
  keeps a bottle's model has not been looked up. The logo is by Krista Corkos and Christopher Wilson, CC BY-NC 4.0.
