# mv7light

Turn off the light on your Shure MV7+ microphone on a Mac, without installing Shure's MOTIV software.

After you install mv7light, the light goes off when you log in and whenever you plug in the mic. One command brings it back.

## Will it work for me?

You need a Mac and a Shure MV7+ connected by USB. The original MV7, without the plus, uses different commands, and mv7light does not work with it. It has been tested on one MV7+ and one Mac with Apple silicon, running macOS 27.

## Install

Open the Terminal app, which is in Applications under Utilities. Paste each command below and press Return.

First, install Apple's free command line tools. If you already have them, Terminal says so, and you can go on.

```bash
xcode-select --install
```

When that finishes, download mv7light and install it.

```bash
git clone https://github.com/juniperkatz/mv7light.git
```

```bash
cd mv7light
```

```bash
./install.sh
```

The light goes off in a few seconds. You do not need an administrator password, and you can delete the downloaded `mv7light` folder afterward.

## Use

| Command | Result |
|---|---|
| `mv7light off` | Turns the light off |
| `mv7light on` | Brings the light back as it was |
| `mv7light status` | Shows whether the light is off or on |

`mv7light on` lasts until you next log in or plug in the mic. To keep the light on for good, remove mv7light.

## Fix a problem

**Terminal says "command not found."** Type the full path, as in `~/.local/bin/mv7light off`.

**mv7light says "No Shure MV7+ found."** Check that the mic is connected by USB. mv7light does not work over the XLR connection.

**mv7light says it could not open the mic, or the mic did not answer.** Quit any Shure software, unplug the mic, plug it back in, and try again.

**The light comes back by itself.** Run `mv7light off`, then look at the log with `cat ~/Library/Logs/mv7light.log`. If the problem continues, [open an issue](https://github.com/juniperkatz/mv7light/issues) and include the log.

## Update

Download mv7light again and run `./install.sh`. The installer replaces the old version and keeps your saved light settings.

## Remove

Plug in the mic, go to the `mv7light` folder, and run this command. If you deleted the folder, download it again first.

```bash
./install.sh --uninstall
```

This brings back your light settings and deletes everything the installer added.

## How it works

The MV7+ has no off setting for its light, so mv7light saves your light settings and then sets the light to solid black at the lowest brightness. It changes only the light. It does not change your sound settings or the mic's firmware, and it does not connect to the internet.

The installer builds one small C program from the source here and adds these files to your account.

| File | Purpose |
|---|---|
| `~/.local/bin/mv7light` | The program |
| `~/Library/LaunchAgents/io.github.juniperkatz.mv7light.plist` | Runs the program at login and when you plug in the mic |
| `~/Library/Application Support/mv7light` | Your saved light settings |
| `~/Library/Logs/mv7light.log` | The log |

## Other tools

[shurectl](https://github.com/Humblemonk/shurectl) controls the sound settings as well as the light, and it runs on Mac, Linux, and Windows.

## Credits and license

The mic's message format comes from [motive-fix](https://github.com/uno432/motive-fix/blob/main/docs/PROTOCOL.md) and an [Omarchy pull request](https://github.com/omacom/omarchy/pull/22443). mv7light is free under the [MIT license](LICENSE), and you use it at your own risk. Shure did not make it and does not support it.
