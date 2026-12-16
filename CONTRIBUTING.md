# Contributing

Thanks for helping! Bug reports, ideas and pull requests are all welcome.

## Reporting a problem

[Open an issue](https://github.com/ogdanimal/FFDimensions-Recomp/issues) with your platform, the game version (1.2.0 or 1.1.3), what happened and the log (the package README says where it is).

## Pull requests

### Licence and sign-off

FFDimensions-Recomp is licensed under the [GPL-3.0](COPYING). By opening a pull request, you agree that your contribution is licensed under the GPL-3.0 too. You keep the copyright on what you write.

Every commit needs a sign-off line:

```
Signed-off-by: Your Name <your@email>
```

`git commit -s` adds it for you. It certifies the [Developer Certificate of Origin 1.1](https://developercertificate.org/): you wrote the change, or you have the right to submit it under this licence.

### No game files or game data

The project never includes anything from the game. Don't add:

- game files (APK, OBB, libraries), or pictures, sounds, music or text taken from them
- tables generated from the game's data (map, script or position dumps, extracted pixels)

Small facts written into the code (an address, a tile number, a sprite rectangle) are fine. Bigger game-derived data is worked out from the player's own files at run time.

Code copied from other projects must come with a licence that allows it in a GPL-3.0 project. Say where it came from, and add it to `THIRD-PARTY.txt`.

### How a pull request lands

1. It's reviewed here, and merged here with your commits as they are (you stay the author).
2. Fixes or additions may go on top in later commits. The pull request says so when that happens.
3. It's tested on the platforms it touches and ships in the next release, which credits you in its notes.

### In the pull request

- What it changes and why
- What you tested, and on which platforms (Windows, Linux, macOS, Android) and game versions (1.2.0, 1.1.3)
- What you couldn't test

Building needs your own copy of the game (see [BUILDING.md](BUILDING.md)). If you can't build, say so: a change can still be reviewed and tested here.
