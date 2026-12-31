# bleep

https://github.com/user-attachments/assets/4b91cf95-caa4-4006-80fb-ab183129384f

54 seconds, starring a terminal. Turn the sound on.

`bleep` plays films, songs and photos in the terminal. In the terminal itself: no window opens.

```sh
bleep film.mkv
bleep song.mp3
bleep photo.heic
```

- **Films** with their sound, in step. H.264, HEVC, VP9, AV1 and the rest of what FFmpeg decodes, 4K and HDR too
- **Subtitles** inside the film or next to it: SRT, WebVTT, ASS with its styles, and the picture subtitles of Blu-ray and DVD
- **Songs** with the album cover, from the file or the folder
- **Photos**, with HEIC, AVIF, WebP, SVG and animated GIF. They zoom and move
- **Speed** from 0.25x to 2x, and voices keep their pitch
- **Keys** like in Vim, and a command line behind `:`

Pictures are sharp in terminals that know the [Kitty graphics protocol](https://sw.kovidgoyal.net/kitty/graphics-protocol/). Tried in Ghostty and Rex, while Kitty and WezTerm should work and still need a test. Other terminals get pictures made of colored half blocks. Over SSH the picture gets smaller until the connection keeps up.

`bleep` never goes online. It has no network code.

## Install

There is no release yet, so you build it. macOS on Apple silicon and Linux work, Windows does not.

You need [mise](https://mise.jdx.dev), which brings the [Blood](https://github.com/anomalyco/blood) compiler, and a few packages:

```sh
xcode-select --install && brew install pkgconf                                   # macOS
sudo apt install clang lld make pkg-config python3 zlib1g-dev gperf nasm         # Ubuntu, Debian
```

Then:

```sh
git clone https://github.com/yogurt1/bleep && cd bleep
mise trust && mise install
mise run deps                    # FFmpeg and other libraries, takes minutes, only once
mise exec -- blood pkg fetch
mise exec -- blood build bleep.main --release -o .blood/bleep
sudo install .blood/bleep /usr/local/bin/
```

## Keys

| Key | Films and songs | Photos |
|---|---|---|
| `h` `l` | back, forward 5 s | move left, right |
| `Ctrl-U` `Ctrl-D` | back, forward 30 s | |
| `H` `L` | back, forward 60 s | |
| `j` `k` | quieter, louder | move down, up |
| `0` `$` or `gg` `G` | start, end | go to an edge |
| `30%` `90G` | jump to 30 %, to second 90 | |
| `+` `-` | | zoom |
| `Space` | pause | pause a GIF |
| `m` | mute | |
| `[` `]` | slower, faster | the same for a GIF |
| `=` | normal speed | fit the screen |
| `a` | next sound track | |
| `s` | next subtitles, or none | |
| `i` | about the file | about the file |
| `?` | help | help |
| `q` or `ZZ` | quit | quit |

A number repeats a key: `5l` goes 25 seconds forward. Arrows work like `h` `j` `k` `l`. So do the same keys in the Russian layout.

## Commands

Press `:` and type. The start of a name is enough, so `:q` quits.

| Command | |
|---|---|
| `:quit` | also `:x`, `:wq`, `:qa` and `:q!`, for your fingers |
| `:pause`, `:play` | |
| `:seek 1:30` | or `+10`, `-10`, `50%`. `:1:30` and `:50%` do the same |
| `:speed 1.5` | 0.25 to 2 |
| `:volume 40` | or `+10`, `-10` |
| `:mute`, `:unmute` | |
| `:subtitles` | lists them. `:subtitles 2`, `:subtitles eng` and `:subtitles off` choose |
| `:audio` | lists the sound tracks. `:audio 2` chooses |
| `:zoom 200` | 100 to 800, or `fit` |
| `:info`, `:keys`, `:help` | |

When a start fits more than one command, the first in `:help` wins: `:s` is `:seek`, `:p` is `:pause`.

## Good to know

- It plays one file and has no playlist
- Text and gradients in SVG files are not drawn
- Films are decoded by the graphics chip on macOS only
- tmux, screen and Zellij get half blocks

## Work on it

```sh
mise exec -- blood check
mise exec -- blood test
mise run e2e                     # plays files in an emulated terminal
mise run linux                   # all of that on Ubuntu, in Docker
```

[CONTEXT.md](CONTEXT.md) explains how it works and why, [TODO.md](TODO.md) lists what is missing. Both are in Russian.

## License

[GPL-3.0-or-later](LICENSE). The libraries keep their own licenses: FFmpeg and FriBidi LGPL, dav1d BSD, libass ISC, HarfBuzz and fontconfig MIT, FreeType FTL, miniaudio MIT-0.
