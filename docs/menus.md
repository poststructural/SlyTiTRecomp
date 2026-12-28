# The game's menus, and what the port adds to them

Read from the lifted code and the menu files on 27 December 2026. Addresses are the guest's. "Read" means from code or data, "seen" means in a run.

## The menus are data

Items, texts, places, fonts and colours are XML in a binary form, inside the player's own `Sly4.psarc.edat`:

| File | Holds |
|---|---|
| `Scripts/UI/Common.xmb` | elements (`MenuItem`, `MenuOption`, `Slider`), the Options pages, Extras, the button hints |
| `Scripts/UI/FrontEnd.xmb` | the title menu |
| `Scripts/UI/InGame.xmb` | the pause menu and everything shown in play |

* Format: `XMLB`; at 0x10 the number of documents, at 0x14 their offsets, the root at 0x38 (read off the files).
  A node is name hash, 0, parent, u16 children, u16 attributes, children array, attribute array, types (4 bits each, low first).
  Attributes are pairs {name hash, value offset}, sorted by hash (the game searches them by halves).
  Types: 0 text (its hash, then the text), 1 whole number, 2 float, 3 size, 4 vector, 5 colour. Hash: upper case, times 31.
* `<clone from=".Common.Elements.MenuItem">` copies an element with all its parts. An attribute with hash 0xFFD1EC91 set to 1 makes it selectable.
* Texts are `$STR_...` keys of `GUI/Strings_<language>.str`, `$BUTTON_...` icons, or plain text. All three can be mixed in one string.
* Fonts: FontBicom (menus), FontDetail, FontMain, FontButtons_PS3 (the button icons).

Loading: 0x4678D8 makes the two documents. 0x4FAF90 adds `.xmb` to the name and opens the file (0x55BDBC); 0x4FAD4C asks the file object for its
size (virtual +0x18) and its bytes (virtual +0xC), checks `XMLB` and turns offsets into addresses. 0x4DFD84 and 0x4DE178 build frames from the nodes.

## Pages and items

The menu object is at `*0xF65CA0`. Frames are found by name with 0x4D55C4(name, below).

| | Title | Pause |
|---|---|---|
| items | Continue, NewGame, LoadGame, Cloud, Options, Unlockables, at y 0 to 240 in steps of 60 | Options, Unlockables, SaveGame, LoadGame, Cloud, Reset, SkipCinematic, Safehouse, Quit ("Go to Main Menu"); they lay themselves out |
| page names by number | table 0xF65CA4 (seen: 7 start screen, 8 main menu, 12 Cross-Save, 13 Options, 16 Game, 17 Controls, 18 Audio, 19 Move List, 20 Help, 22 Extras) | table 0xF65E94 (4 Pause, 5 Options, 6 Game, 7 Controls, 8 Audio, 9 Help) |
| go to page n | 0x4665E0(menu, 1, n) | 0x470770(menu, n, 0) |
| messages handled by | 0x473500 | 0x476C90 |

Both menus open the same Options frames in `Common.xmb`, so one new page serves both.

Options the game already has: subtitles, radar, brightness, 3D, language (Game); camera left/right and up/down, vibration (Controls);
sound effects, music, speech and film volume (Audio); reset on each page. They are kept in the player's save, not in a file of ours.

## Messages, input, sounds

0x48AFE4 reads the pad into the menu's own record. 0x48B328 gets every menu message as {type, pad, menu, frame, extra} and passes it to 0x479420.
Both are called through a pointer (0xF39CC0, 0xF39CC8), so the port can put its own function in front.

| Type | Meaning (read) |
|---|---|
| 0, 1 | focus leaves, focus comes |
| 5, 6 | select, back |
| 10, 11 | right, left on a value |
| 3 | every frame |
| 4 | the cursor moves |
| 12, 13 | page opening, page open |
| 14, 15 | page closing, page closed |
| 16 | write the page's values again |

The page is known by the hash of its frame (+0x80), the item too. Text is set with virtual +0xBC, shown or hidden with +0x58; +0xC gives the kind (3 = text).

Sounds are cues in the menu object, played with 0x44C494: +0x1285F8 move, +0x1285FC select, +0x1285EC page opens, +0x128600 back, +0x128604 a switch, +0x128608 a slider.

Yes/no question: 0x489A80 opens the game's own box ("Cross Yes, Circle No"). It has no cursor, and it needs a running level, so it can't serve the title menu.

## What the port does with this

The two file functions above are also called through a pointer. When the game loads one of the three files, the port hands over the player's own file
with a few nodes added in memory. Nothing is written to disk, no archive is changed, and the source holds only our own node names and texts.

Added: `PC` in Options, the page `Options_PC`, `QuitGame` in the title and pause menus, and the page `Options_Quit` with No and Yes.
A page of ours opens under the number of a page of the game, with its own frame name, so sounds, hints and page changes are the game's:
`Options_PC` on the wide plate of Game (title 0x10, pause 6), `Options_Quit` and `Options_Keep` on the small plate of Options (0xD, 5).
The game's own name goes back into the table when the page closes.
`Options_PCKeys` (keys and buttons) is on the plate of Controls (0x11, 7), which is lower than Game's: six rows of keys, the description at y 465.
`Options_PCTaken` (a key that is already used: Move It Here, Use for Both, Cancel) and `Options_PCKeysReset` are on the small plate.

**Is a menu up in a level?** The byte at +0x1F of the pause menu object: 0 none, 3 a yes/no question, 4 and up the pause pages. "Job Failed!" is not in it: the level's
own state byte is 10 then. On the title: 7 the start screen, any other number a menu.
**Button pictures in a text:** `$BUTTON_X`, `$BUTTON_CIRCLE`, `$BUTTON_SQUARE`, `$BUTTON_TRIANGLE`, `$BUTTON_LTRIG1` to `3`, `$BUTTON_RTRIG1` to `3`, `$BUTTON_START`, `$BUTTON_SELECT`.

**Text on the plates.** The plates are models. The object from 0x365C24 has at +8 its data; there, +0x94 and +0x98 are the list of a plate's states and
its length, 16 bytes each: +4 the state's pairs, +8 their number. A pair is 16 bytes: +4 the page's frame, +8 one of its groups (Header, Data, Menu, Desc).
0x3742E0 puts each group on the model while its page is visible. A page that isn't in the list opens and takes input, but its text stays at 0,0,0 and is
not seen (seen in runs 334 and 335). So while a page of ours is open it stands in the list for the page whose plate it borrows (runs 336 and 338).

**The loader's two calls.** Only the menu loader's own calls get the enlarged file: return address 0x4FADD0 for the size and 0x4FAE5C for the bytes. The file
object passes the size question on to another object of its class, so adding the extra room at every call added it twice, and no text loaded at all.

Considered: writing a changed copy of the archive to a folder of ours (as ratchet-tod-recomp is said to do). The archive is several GB, a copy goes
stale, and here it isn't needed. None of that project's code was read or used.
