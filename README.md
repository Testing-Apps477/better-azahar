![Azahar Emulator](https://azahar-emu.org/resources/images/logo/azahar-name-and-logo.svg)

![Current Release](https://img.shields.io/github/v/release/azahar-emu/azahar?label=Current%20Release)
![Current Prerelease](https://img.shields.io/github/v/release/azahar-emu/azahar?include_prereleases&label=Current%20Prerelease)

![GitHub Downloads](https://img.shields.io/github/downloads/azahar-emu/azahar/total?logo=github&label=GitHub%20Downloads)
![Google Play Downloads](https://playbadges.pavi2410.com/badge/downloads?id=io.github.lime3ds.android&pretty&label=Play%20Store%20Downloads)
![Flathub Downloads](https://img.shields.io/flathub/downloads/org.azahar_emu.Azahar?logo=flathub&label=Flathub%20Downloads)
![CI Build Status](https://github.com/azahar-emu/azahar/actions/workflows/build.yml/badge.svg)

**Azahar** is a free and open-source high level Nintendo 3DS emulator for PC and mobile devices. Our goal is to give 3DS owners a place to enjoy their library of titles with improvements to the original hardware, such as higher resolutions, modern controllers or save states. The emulator also serves as a debugging hub for homebrew developers and as a research and preservation platform for the 3DS ecosystem.

The project continues the legacy of **Citra** and is actively developed by a community of contributors.

*Azahar is not affiliated with or endorsed by Nintendo.*

# About this version

This is a modified version of Azahar, and isn't made or supported by the Azahar team.

- **Installing:** download the newest Windows zip from the [Releases](https://github.com/testing-apps477/better-azahar/releases) of this repository, extract it, and run `azahar.exe`.
- **Updating:** *Help > Check for Updates* downloads and installs the newest release of this repository, then restarts Azahar. If a game is running, the update is installed when you close Azahar. Settings, saves and games are kept.
- **Official Azahar releases:** *Help > Check for Official Azahar Release* only tells you whether there is one that this version doesn't include yet. It never installs it, because that would replace this version.

## Quick menu and save states

Press *F1* in a game to open the quick menu. It has the save states, achievements, graphics settings of the game, cheats, sound and speed, and is used with the buttons of the emulated 3DS, the arrow keys or the mouse. Until the game is closed, it opens where you left it.

*Cheats > Load Cheat File* in the quick menu adds the cheats of a text file to the ones of the game, or replaces them. Hide the ones you don't need with *X* or their *Hide* button. That only takes them out of the quick menu, and *Hidden Cheats* at the end of the list brings them back. *Y* or *Delete* deletes a cheat for good.

There are 999 save state slots. A game starts with its newest save state selected, but doesn't load it. Going to another slot shows its picture and time.

| Hotkey | Default |
| --- | --- |
| Open Quick Menu | *F1* |
| Save to Current Save State | *Ctrl+F1* |
| Load Current Save State | *Ctrl+F2* |
| Previous Save State | *Ctrl+F3* |
| Next Save State | *Ctrl+F4* |

Change them in *Emulation > Configure > Controls*. *Emulation > Empty Save State Slots* shows how much space the save states of the game take and deletes them. It's also in the menu that opens when you right-click a game in the list.

Save states keep working after an update, as long as both versions are based on the same official Azahar release. For that, changes in this repository must not change what is stored in a save state (the `serialize` functions).

## Controllers

*Emulation > Configure > Controls* has everything for controllers on one page: the controller profile, its buttons and all hotkeys.

Every controller has its own profile with its own hotkeys. A controller that is used for the first time gets one that is already set up, and the profile of the controller that you use is loaded automatically, also during a game. Controllers that tell Windows the same type and name share a profile.

Hold the hotkey button and press another one for a hotkey. These are the defaults, with the names of an Xbox controller:

| Hold *Back* and press | Hotkey |
| --- | --- |
| *Y* | Open Quick Menu |
| *RB* / *LB* | Save to / load current save state |
| D-pad left / right | Previous / next save state |
| *A* | Pause or continue |
| *X* | Capture screenshot |
| *RT* | Toggle turbo mode |
| *Start* | Stop emulation |

The game doesn't see the buttons of a hotkey combination. It only sees *Back* if you press it quickly on its own. A combination of two buttons also works without the hotkey button, such as holding *L3* and pressing D-pad right.

Every change to `master` is built, tested and published by `.github/workflows/release.yml`. Merge an official release into `master` to add it.

Everything below is from the official project.

# Installation

### Windows

Azahar is available as both an installer and a zip archive.

Download the latest release in your preferred format from the [Releases](https://github.com/azahar-emu/azahar/releases) page.

If you are unsure of whether you want to use MSVC or MXE, use MXE.

---

### MacOS

To download a build that will work on all Macs, you can download the `macos-universal` build on the [Releases](https://github.com/azahar-emu/azahar/releases) page.

Alternatively, if you wish to download a build specifically for your Mac, you can choose either:

- `macos-arm64` for Apple Silicon Macs
- `macos-x86_64` for Intel Macs

---

### Android

There are two variants of Azahar available on Android, those being the Vanilla and Google Play builds.

The Vanilla build is technically superior, as it uses an alternative method of file management which is faster, but isn't permitted on the Google Play store.

For most users, we currently recommended downloading Azahar on Android via the Google Play Store for ease of accessibility:

<a href='https://play.google.com/store/apps/details?id=io.github.lime3ds.android'><img width='180' alt='Get it on Google Play' src='https://raw.githubusercontent.com/pioug/google-play-badges/06ccd9252af1501613da2ca28eaffe31307a4e6d/svg/English.svg'/></a>

Alternatively, you can install the app using Obtainium, allowing you to use the Vanilla variant:
1. Download and install Obtainium from [here](https://github.com/ImranR98/Obtainium/releases) (use the file named `app-release.apk`)
2. Open Obtainium and click 'Add App'
3. Type `https://github.com/azahar-emu/azahar` into the 'App Source URL' section
4. Click 'Add'
5. Click 'Install', and select the preferred variant

If you wish, you can also simply install the latest APK from the [Releases](https://github.com/azahar-emu/azahar/releases) page.

Keep in mind that you will not recieve automatic updates when installing via the APK.

---

### Linux

The recommended format for using Azahar on Linux is the Flatpak available on Flathub:

<a href='https://flathub.org/apps/org.azahar_emu.Azahar'><img width='180' alt='Download on Flathub' src='https://dl.flathub.org/assets/badges/flathub-badge-en.png'/></a>

Azahar is also available as an AppImage on the [Releases](https://github.com/azahar-emu/azahar/releases) page.

# Build instructions

Please refer this repository's [wiki](https://github.com/azahar-emu/azahar/wiki/Building-From-Source) for build instructions

# How can I contribute?

### Pull requests

If you want to implement a change and have the technical capability to do so, we would be happy to accept your contributions.

If you are contributing a new feature, it is highly suggested that you first make a Feature Request issue to discuss the addition before writing any code. This is to ensure that your time isn't wasted working on a feature which isn't deemed appropriate for the project.

After creating a pull request, please don't repeatedly merge `master` into your branch. A maintainer will update the branch for you if/ when it is appropriate to do so.

### Language translations

Additionally, we are accepting language translations on [Transifex](https://app.transifex.com/azahar/azahar). If you know a non-english language listed on our Transifex page, please feel free to contribute.

> [!NOTE]
> We are not currently accepting new languages for translation. Please do not request for new languages or language variants to be added.

### Compatibility reports

Even if you don't wish to contribute code or translations, you can help the project by reporting game compatibility data to our compatibility list.

To do so, simply read https://github.com/azahar-emu/compatibility-list/blob/master/CONTRIBUTING.md and follow the instructions.

Contributing compatibility data helps more accurately reflect the current capabilities of the emulator, so it would be highly appreciated if you could go through the reporting process after completing a game.

# Minimum requirements

Below are the minimum requirements to run Azahar:

### Desktop

```
Operating System: Windows 10 (64-bit), MacOS 13.4 (Ventura), or modern 64-bit Linux
CPU: x86-64/ARM64 CPU (Windows for ARM not supported).
     Single core performance higher than 1,800 on Passmark.
     SSE4.2 required on x86_64.
GPU: OpenGL 4.3 or Vulkan 1.1 support
Memory: 2GB of RAM. 4GB is recommended
```
### Android

```
Operating System: Android 10.0+ (64-bit)
CPU: Snapdragon 835 SoC or better
GPU: OpenGL ES 3.2 or Vulkan 1.1 support
Memory: 2GB of RAM. 4GB is recommended
```

# What's next?

We share public roadmaps for upcoming releases in the form of GitHub milestones.

You can find these at https://github.com/azahar-emu/azahar/milestones.

# Join the conversation

We have a community Discord server where you can chat about the project, keep up to date with the latest announcements, or coordinate emulator development.

Join at https://discord.gg/4ZjMpAp3M6
