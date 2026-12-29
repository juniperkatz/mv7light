# mv7light

mv7light turns off the light on a Shure MV7+ microphone on a Mac, without Shure's MOTIV software. Once installed, it turns the light off at login and whenever the mic is plugged in.

It works only with the MV7+ connected by USB. The original MV7 uses a different set of commands.

## Install

The installer builds the program on your Mac, so it needs Apple's command line tools. If you do not have them, run `xcode-select --install` first.

    git clone https://github.com/juniperkatz/mv7light.git
    cd mv7light
    ./install.sh

The installer puts the program in `~/.local/bin` and a LaunchAgent in `~/Library/LaunchAgents`. You do not need an administrator password.

## Use

    mv7light off
    mv7light on
    mv7light status

The mic has no off setting for its light, so `off` sets it to solid black at the lowest brightness. It saves your settings first, and `on` restores them. The program changes only the light. It does not touch sound settings or firmware.

If Terminal cannot find `mv7light`, run `~/.local/bin/mv7light` instead.

## Remove

    ./install.sh --uninstall

This restores your light settings and deletes the program, the LaunchAgent, the log, and the saved settings.

## Other tools

[shurectl](https://github.com/Humblemonk/shurectl) controls every MV7+ setting, including gain, tone, and the light, from a Mac, Linux, or Windows terminal. Use it if you want more than the light.

## Credits

The message format comes from [motive-fix](https://github.com/uno432/motive-fix/blob/main/docs/PROTOCOL.md) and an [Omarchy pull request](https://github.com/omacom/omarchy/pull/22443). This project is not affiliated with Shure. It was tested on one MV7+, and you use it at your own risk.

## License

MIT. See [LICENSE](LICENSE).
