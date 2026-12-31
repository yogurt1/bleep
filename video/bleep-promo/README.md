# Promo film of bleep

53.8 seconds, 1920×1080, 60 fps. The picture, the music and the sound effects are made by code: a [Bloodshot](https://github.com/anomalyco/bloodshot) film in the Blood language. Everything on the screens inside the film is the real `bleep`, recorded while the same keys were pressed.

The result is `../bleep-promo.mp4`, which is too large for Git. `docs/promo.mp4` is made from it. It has to be under 10 MB:

```sh
ffmpeg -i video/bleep-promo.mp4 -c:v libx264 -preset veryslow -tune animation -b:v 1240k -pass 1 -an -f null /dev/null
ffmpeg -i video/bleep-promo.mp4 -c:v libx264 -preset veryslow -tune animation -b:v 1240k -maxrate 6M -bufsize 8M -pass 2 -c:a aac -b:a 128k -movflags +faststart docs/promo.mp4
```

GitHub plays no video from the repository, only one uploaded as an attachment. This uploads it and prints the address. The address goes into the README on a line of its own. It is the request that `gh issue create --attach` makes, without the issue:

```sh
gh api -X POST "https://uploads.github.com/user-attachments/assets?name=bleep-promo.mp4&content_type=video%2Fmp4&repository_id=$(gh api repos/yogurt1/bleep --jq .id)" \
  -H 'Content-Type: application/octet-stream' --input docs/promo.mp4 --jq .url
```

## Render

```sh
git clone https://github.com/anomalyco/bloodshot && cd bloodshot
git checkout 83813db
cp -R <bleep>/video/bleep-promo src/examples/flagship/bleep_promo

./scripts/bloodshot verify bleep_promo                         # expect CLEAN, makes the sound too
export BLOODSHOT_DENOISE=oidn BLOODSHOT_SPP=32
./target/bleep_promo -o open.mp4 --preset master --no-audio --shutter-samples 1 --to f634
./target/bleep_promo -o cards.mp4 --preset master --no-audio --from f634 --to f3226
ffmpeg -i open.mp4 -i cards.mp4 -i target/bleep_promo_mix.wav \
  -filter_complex '[0:v]eq=saturation=1.2[a];[a][1:v]concat=n=2:v=1:a=0,format=yuv420p[v]' \
  -map '[v]' -map 2:a -c:v libx264 -preset slow -crf 13 -tune animation -colorspace bt709 -color_primaries bt709 \
  -color_trc bt709 -c:a aac -b:a 256k -t 53.7667 -movflags +faststart <bleep>/video/bleep-promo.mp4
./scripts/bloodshot qa --video <bleep>/video/bleep-promo.mp4   # flashes: expect no violations
```

Blood 0.0.23 comes from `mise install blood`. The denoiser is Intel Open Image Denoise, `BLOODSHOT_OIDN_LIB` points to its library. The first 634 frames are ray traced and take ten minutes on an Apple M3 Max, the other 2592 take one.

The mix is written to `target/bleep_promo_mix.wav` once. Delete that file after a change of `sound.blood`.

## The screens inside

The film that `bleep` plays is this film's own happy take, 15 seconds of dancing. To make it, and what is recorded from it:

```sh
BLEEP_REEL=1 ./target/bleep_promo -o reel.mp4 --size 1280x720 --preset master --no-audio --shutter-samples 1
ffmpeg -stream_loop 5 -i reel.mp4 -f lavfi -i anullsrc=r=48000:cl=stereo -i assets/film.srt -map 0:v -map 1:a -map 2:s \
  -vf eq=saturation=1.2 -c:v libx264 -crf 14 -c:a aac -c:s srt -metadata:s:s:0 language=eng \
  -metadata:s:s:0 title=English -disposition:s:0 default -t 92.2 media/film.mkv
BLEEP_REEL=1 ./target/bleep_promo -o photo.mp4 --size 3840x2160 --preset master --no-audio --shutter-samples 1 --from f690 --to f691
ffmpeg -i photo.mp4 -vf eq=saturation=1.2 -frames:v 1 -q:v 2 media/photo.jpg
uv run --with pillow python cover.py media/cover.jpg assets/RubikMonoOne-Regular.ttf
ffmpeg -f lavfi -i anullsrc=r=48000:cl=stereo -i media/cover.jpg -map 0 -map 1 -t 184 -c:v copy -disposition:v attached_pic \
  -id3v2_version 3 -metadata title='1 kHz' -metadata artist='The Terminals' -metadata album='Test Tones' media/1khz.mp3
./record.sh /usr/local/bin/bleep media
```

The song and the film are silent, because the recorder makes no sound of its own.

## Files

- `cues.blood`: when each card starts, in beats of 125 BPM. The picture and the sound both read it
- `set.blood`: the studio, the terminal and its dance. `mouth.blood` is its mouth, taken from the loudness of its voice
- `cards.blood`: the flat cards, and the keys that are pressed on them
- `kit.blood`: the colors of the test card, type and small shapes
- `sound.blood`: score, effects, voices, the censor's tone and the master
- `record.sh`, `record.py`: record the player. The keys and their times in `record.sh` have to match `cards.blood`
- `voices.py`: speaks the voices. `cover.py`: draws the album cover

When the player looks different, record it again. When the numbers on the 4K card change, change them in `cards.blood`.

## Sources

- `RubikMonoOne-Regular.ttf`: [Rubik Mono One](https://fonts.google.com/specimen/Rubik+Mono+One), OFL 1.1
- `IBMPlexMono-Medium.ttf`: [IBM Plex Mono](https://github.com/IBM/plex), OFL 1.1
- `narrator.wav`, `terminal.wav`: synthetic voices from a description, made with [Qwen3-TTS VoiceDesign](https://github.com/QwenLM/Qwen3-TTS). They copy no person
