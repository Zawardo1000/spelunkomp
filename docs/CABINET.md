# Cabinets, frontends and the command line

How to start one game by itself (from a command, a shortcut, or a frontend such as LaunchBox), and how to run the
whole collection on a cabinet without a mouse.

## Start one game

Give the launcher program `--play` and the game's id ([the list](#game-ids)). The launcher's window does not open: the
game starts straight away, with the settings, controls and ROM set the launcher has for it.

| System | Command |
| --- | --- |
| Windows | `spelunkomp-launcher.exe --play ddonpach` |
| macOS | `/Applications/Spelunkomp.app/Contents/MacOS/spelunkomp-launcher --play ddonpach` |
| Linux | `./spelunkomp-launcher --play ddonpach` |

- **Open the launcher normally once first**, and show it your ROM folder. A game whose set it has not found says so
  instead of starting.
- **Full screen**: switch on Full screen in the launcher's Settings, or add `-- --fullscreen` to the command. What comes
  after `--` goes to the game: `spelunkomp-launcher.exe --play ddonpach -- --fullscreen`.
- **Quitting the game ends the command too**, so a frontend comes back by itself. In a Windows batch file, use
  `start /wait "" spelunkomp-launcher.exe --play ddonpach` to wait for it.
- In a frontend, add each game with `spelunkomp-launcher.exe` as the program and `--play <id>` as its parameters.
- Start games this way, not with the game's own program (`ddonpach.exe`): that one does not know your ROM folder or
  your settings unless it is told them.

## A cabinet without a frontend

The launcher can be the cabinet's menu. In its **Settings**, the **Start up** card has:

- **Open with the computer**: the launcher opens when you sign in.
- **Launcher full screen**.
- **Start a game**: one game, a random one, or a random favorite, started full screen as the launcher opens. Quitting it
  comes back to the launcher.
- **Restart and shut down**: adds both to the in-game menu (its System tab) and to the launcher.

## Arcade controls that are a keyboard

An encoder that Windows sees as a USB keyboard works. Set the game's controls to the keys it sends on the launcher's
**Controllers** page, for both players. The launcher and the in-game menu have keys of their own, which cannot be changed,
so the encoder has to send these as well:

| To | In the launcher | In a game's menu |
| --- | --- | --- |
| Move | arrows | arrows |
| Choose | Space or Enter | Space or Enter |
| Go back | Esc (to the tabs) | Backspace |
| Change tab | Esc, then left and right | up to the tabs, then left and right (or Q and E) |
| Open or close the menu | | Esc or F1 (and Tab, if no control uses it) |

So a stick that sends the arrows, a button that sends Space or Enter and one that sends Esc are enough:

- **To leave a game**: Esc, up past the tabs to the row at the top of the menu, then **Quit game**, chosen twice (the
  second press confirms).
- **To close the launcher** (when it is full screen): Esc, then right past the last tab to the X.

An encoder that Windows sees as a gamepad needs nothing set for the menus: Start and Select (coin) together open the
in-game menu.

## Game ids

| Game | Id |
| --- | --- |
| Air Gallet | `agallet` |
| Akai Katana | `akatana` |
| Armed Police Batrider | `batrider` |
| Batsugun | `batsugun` |
| Batsugun Special Version | `batsugunsp` |
| Battle Bakraid | `bbakraid` |
| Battle Garegga | `bgaregga` |
| Dangun Feveron | `dfeveron` |
| Deathsmiles | `deathsml` |
| Deathsmiles MegaBlack Label | `dsmbl` |
| DoDonPachi | `ddonpach` |
| DoDonPachi Dai-Fukkatsu Black Label | `dfkbl` |
| DoDonPachi Dai-Fukkatsu Ver 1.0 | `ddpdfk10` |
| DoDonPachi Dai-Fukkatsu Ver 1.5 | `ddpdfk` |
| DoDonPachi Dai-Ou-Jou | `ddpdoj` |
| DoDonPachi Dai-Ou-Jou Black Label | `ddpdojblk` |
| DoDonPachi Dai-Ou-Jou Blue Label | `ddpdojblue` |
| DoDonPachi II: Bee Storm | `ddp2` |
| DoDonPachi SaiDaiOuJou | `ddpsdoj` |
| Dogyuun | `dogyuun` |
| DonPachi | `donpachij` |
| DonPachi (US 1.12) | `donpachi` |
| ESP Ra.De. | `esprade` |
| Espgaluda | `espgal` |
| Espgaluda II | `espgal2` |
| FixEight | `fixeight` |
| Guwange | `guwange` |
| Guwange Blue Label | `guwanges` |
| Guwange: Omen | `guwangeo` |
| Hotdog Storm | `hotdogst` |
| Ibara | `ibara` |
| Ibara Kuro | `ibarablk` |
| Ketsui Arrange | `ketarr` |
| Ketsui: Kizuna Jigoku Tachi | `ket` |
| Ketsui: Kizuna Jigoku Tachi IKD 2007 Special | `ketikd` |
| Mazinger Z | `mazinger` |
| Muchi Muchi Pork! | `mmpork` |
| Mushihimesama | `mushisam` |
| Mushihimesama Futari Black Label | `futariblj` |
| Mushihimesama Futari Black Label Another Ver (2009) | `futaribl` |
| Mushihimesama Futari Ver 1.0 | `futari10` |
| Mushihimesama Futari Ver 1.5 | `futari15` |
| Mushihimesama Matsuri Ver 1.5 | `matsuri15` |
| Pink Sweets | `pinkswts` |
| Pink Sweets Suicide Club | `pinkswtssc` |
| Truxton II | `truxton2` |
| V-Five | `vfive` |
