# Notes for agents

- Adding a game: [docs/ADDING_A_GAME.md](docs/ADDING_A_GAME.md), every file a game has, what a new board needs, and the
  checks. Read the board's own document first: [CAVE68K](docs/CAVE68K.md), [LINDA](docs/LINDA.md), [PGM](docs/PGM.md),
  [PSIKYO](docs/PSIKYO.md), [PSIKYOSH](docs/PSIKYOSH.md), [SEIBUCOP](docs/SEIBUCOP.md), [SEIBUSPI](docs/SEIBUSPI.md), [SEIBUV30](docs/SEIBUV30.md), [SETA](docs/SETA.md), [SKNS](docs/SKNS.md),
  [SSV](docs/SSV.md), [TOAPLAN2](docs/TOAPLAN2.md).
- The rules: [CONTRIBUTING.md](CONTRIBUTING.md). Nothing from a game goes in the repository (no ROM data, keys, dumps,
  translated code, recordings); never point to where ROM sets can be found; no emulator code beyond what
  `THIRD_PARTY_NOTICES.md` lists; nothing outside `games/` names one game's addresses.
- Every feature is opt-in, and with every feature off a game runs as the board runs it (same frames, same slowdown).
  No added input lag: [docs/LAG.md](docs/LAG.md). Slowdown is the board's: [docs/SLOWDOWN.md](docs/SLOWDOWN.md).
- `recomp-common/` is a copy of another repository: never edit it here (`make check-common`).
- How it works: [docs/TOOLKIT.md](docs/TOOLKIT.md). Building: [docs/BUILDING.md](docs/BUILDING.md). Releases:
  [docs/RELEASING.md](docs/RELEASING.md). What the project offers: [README.md](README.md).
- `make check` needs no game. The checks that play a game need the player's own ROM sets.
