# Ultimate Vehicle Pack Garage

## [Download Garage.exe for Windows x64](https://github.com/cadaias/Ultimate-Vehicle-Pack-Garage/releases/latest/download/Garage.exe)

[Release notes and SHA-256 checksum](https://github.com/cadaias/Ultimate-Vehicle-Pack-Garage/releases/latest)

1. Download **Garage.exe** above and run it on Windows. No source build is needed.
2. Close the game and launcher. Select the full game folder for build **1.0.2.1** and your launcher in Garage. For Tequila 0.7.2, choose **Native PC** and keep the pack location separate.
3. Choose **Install all four**. Allow about **7.2 GiB of downloads** and **23 GiB free** for a fresh install. Garage fetches the packages from the existing external collection server.
4. Click **Play with Tequila**, load story mode and press **F5**.

The Windows executable is unsigned. Verify the file against the release checksum before running it. Use only with a game and mod content you are authorized to use. Back up your saves and mods before installing.

## Project

Windows x64 launcher, installer and vehicle menu integration for Tequila, Vodka and LarpCity.

**Native PC test result:** Tequila 0.7.2 with game build 1.0.2.1 registered **122 of 122 vehicles** in story mode. The player confirmed F5 worked. That result covers the local development build. Individual cars, other launcher versions and every possible mod combination have not been tested.

## What is included

- **GarageTequila** contains the C# launcher, installer, package builder, detection and rollback logic, Windows UI, C++ VM6 bridge and tests.
- **PackSource** contains the Vice Mods integration source with the archive startup timing change, vehicle menu and streaming support.
- **build.ps1** runs the launcher tests and builds the integration using local dependencies.

The source tree contains no game executable, saves, vehicle models, textures, game-derived pin tables, download feed, signing keys or prebuilt plugins. The 7 GB collection is downloaded separately by the release executable. The external menu, trainer, VM6 runtime and launchers are separate upstream projects.

The portable release uses the verified 0.1.7 plugin from the downloaded package on fresh installs. It preserves the recognized synchronized plugin if already present. The development build embeds its own synchronized plugin. The portable build passed setup and signed download checks. The 122-car in-game result above was recorded with the development build.

## Run the launcher tests

From the repository root on Windows with .NET Framework 4.8, run the following in PowerShell.

```powershell
.\build.ps1 -TestsOnly
```

The test suite uses fixtures and a loopback server. It does not start the game or install mods into a real game folder.

## Build with local dependencies

Use the x64 Native Tools Command Prompt for Visual Studio 2022 with Desktop development with C++, a Windows SDK, CMake 3.24 or newer and .NET Framework 4.8. Use a short checkout path.

1. Locate the matching Ultimate Vehicle Pack 0.1.7 source distribution from [Vice Mods](https://vicemods6.com/). Supply its original **sdk/include/vm6** and **pins** directories under a single local directory. Keep those inputs outside version control.
2. Run the command below, replacing the example path with that directory.

```bat
powershell -NoProfile -File build.ps1 -Dependencies "C:\UVP-dependencies"
```

The script builds the pack plugin and bridge, checks the native layouts and archive timing, and embeds both DLLs into **out/GarageStudio.exe**. The DLL fingerprints are generated from the build outputs. Studio is the package builder. Use it with packages you have permission to distribute. Keep the signing key outside the repository, package and upload directories.

For an existing signed collection, pass **-Collection** and a UTF-8 JSON file containing Name, Url (HTTPS base ending in /), Key (public RSA XML), Credits and Link. This also builds **out/Garage.exe**. Supply your own authorized feed. Never embed private keys.

To build the downloadable variant, add **-Portable** alongside **-Collection**. This mode needs the VM6 SDK headers but no pin tables. It omits the embedded pack DLL. Run **.\Test-Collection.ps1** in Windows PowerShell to verify the signed feed and sample the first and last blocks of each archive. This test uses the network.

Optional diagnostic builds can generate a local function comparison table by running **python MakeTrainerChecks.py "C:\tequila-win64"** in GarageTequila before building. This requires the corresponding local **profiles/natives.1.0.2.1.json** and **VehiclePack/game_scarlett_master.exe**. The default build omits that diagnostic table.

## Using a configured collection

Use the matching package versions below. Close the game and Tequila before setup. Back up your saves and existing mods.

| Package | Version |
| --- | --- |
| Mod Menu | 0.4.0 |
| Vehicles Trainer | 0.3.0 |
| Ultimate Vehicle Pack | 0.1.7 |
| VM6 Loader Support | 2.4.2 |

1. Select the full game folder in Tequila and choose Native PC. In Garage, verify the game folder, separate pack location and Tequila launcher.
2. Install the collection, then use **Play with Tequila** in Garage. Load story mode and press **F5**.
3. If the list is empty, check **mods/UVP-Tequila/runtime.log** under Tequila for the current process. The successful run reported `vehicle native backend bound` followed by `configured=122 available=122 catalog_ready=1`.

Tequila Native PC adds two sections to the executable image. Garage checks the prepared executable before launch and generates a separate Native PC trainer from the exact supported trainer build, changing the expected image size. Classic keeps the original trainer. Avoid copying a generated trainer across versions. The archive startup change lets the first request wait briefly for verification to finish.
portwatch-verify-hms4t85r2wxc
## Credits and scope

Vice Mods contributors authored the upstream pack integration. See [their license](PackSource/LICENSE) and [credits](PackSource/CREDITS.md). The upstream MIT notice applies to the integration code it covers. Vehicle content, SDK inputs, game data and trademarks remain with their owners. This is an independent community project.
