# PoweredMaverick

Windows x64 launcher for the native PC recompilations of Mega Man Powered Up and Mega Man Maverick Hunter X.

## Play from the Windows build

Extract the complete ZIP into a writable folder. Put either or both original, uncompressed US PSP disc images in **ISOs**, open **PoweredMaverick.exe** and select **Play**.

| Title | US disc | Exact filename |
| --- | --- | --- |
| Mega Man Powered Up | ULUS10091 | ISOs\PoweredUp.iso |
| Mega Man Maverick Hunter X | ULUS10068 | ISOs\MaverickHunterX.iso |

The player works offline. Keep Runtime alongside the launcher. Windows Media Foundation and the Visual C++ x64 runtime may be required.

## Render resolution

Choose the internal resolution on each game card. The launcher remembers your choices locally.

| Scale | Internal resolution |
| --- | --- |
| 1x | 480 × 272 |
| 2x | 960 × 544 |
| 3x HD | 1440 × 816 |
| 4x Full HD | 1920 × 1088 |

Powered Up defaults to Auto. It starts at 3x and steps down for the rest of the session if 10 of 16 consecutive 3D updates take over 24 ms. F4 switches to manual scaling for the session. Pick fixed 3x or 4x to keep HD throughout gameplay. Higher scales can slow gameplay and sound on this CPU renderer. Menus, movies, sprites and textures retain their original source detail.

Maverick Hunter X defaults to 3x. Resize or maximize the window to fit your display. The renderer preserves the original aspect ratio. Try a lower setting if gameplay slows.

## Controls and saves

**Powered Up** verifies the disc and prepares the game executable, modules and two Media Engine files from its bundled update. The first launch takes longer. The 589 generated files stay in Cache\ULUS10091. Keep the ISO in place for gameplay. If a file is missing or damaged, the launcher recreates the cache and preserves the old directory with an .old suffix. You can remove Cache with the games closed. Keep your saves in Saves\PoweredUp\test-profile.

Enter starts or pauses. Use the arrows to move, X to jump or confirm, A to fire and Z to cancel. Press Q at Stage Select, then Up and X to save.

**Maverick Hunter X** reads BOOT.BIN from the verified disc at startup. Enter starts, arrows move, Z confirms, X fires and Escape exits. The Windows preview has a temporary profile, skips movies and has no audio. Progress is lost on exit.

## Source and build

The source checkout contains the launcher, ISO preparation code, file layout, hashes and integration scripts. The two compiled PC game engines are separate build inputs. Building this checkout alone produces the launcher. The player ZIP is assembled locally with the engines and helper. Its binary dependencies need separate review before redistribution.

Run build.cmd on Windows x64 with the .NET Framework 4.x compiler. To assemble the player, use Python 3.11+, Git, MinGW-w64 and Visual Studio x64 Build Tools. Start with the compiled PoweredUpNative and MaverickHunterXRecomp projects beside this checkout. The latter must include its translated object files in build. From this folder, run the following commands.

    git clone https://github.com/John-K/pspdecrypt.git local/pspdecrypt
    git -C local/pspdecrypt checkout c156627db7634d395c380c0a9589130f603307fc
    git clone --depth 1 --branch OpenSSL_1_1_1w https://github.com/openssl/openssl.git local/openssl
    git clone --depth 1 --branch v1.3.1 https://github.com/madler/zlib.git local/zlib
    python native/build_importer.py
    python native/export_powered.py ../PoweredUpNative local/import-build/pspdecrypt.exe
    python native/build_powered.py
    python native/build_maverick.py
    build.cmd
    python native/package.py

The helper is a separate build of pspdecrypt. See notices for its license and the OpenSSL and zlib notices. This product includes software developed by the OpenSSL Project for use in the OpenSSL Toolkit. This product includes cryptographic software written by Eric Young (eay@cryptsoft.com). The game hosts use psprecomp and the Powered Up build loads FFmpeg libraries.

## Verification

Run PoweredMaverick.exe --check from a terminal to verify discs and prepare the cache. Use --smoke for a Powered Up title-window check with separate saves and a Maverick Hunter X module and disc-read test. The exit code counts failures, including absent discs. Installed games can be played independently.

The package script uses an explicit file list. Never upload an entire working directory, private build history, ISO, cache, test output or saves.
