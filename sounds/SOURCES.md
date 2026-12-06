# Sounds (AMOLED-1.8 speaker)

Everything here is **CC0**: free to use, change and ship with no credit required. CC0 was the only
licence considered, so the firmware and release binaries carry no licensing obligations. Credit is
given anyway, as a courtesy:

> Sound effects and music by Juhani Junkala (CC0) and Kenney.nl (CC0).

## Where they come from

| Pack | Author | Used for | Where |
|---|---|---|---|
| The Essential Retro Video Game Sound Effects Collection (512 sounds) | Juhani Junkala | Most effects | https://opengameart.org/content/512-sound-effects-8-bit-style |
| Chiptune Adventures (4 tracks, WAV) | Juhani Junkala | Music: home, minigames, battles | https://opengameart.org/content/4-chiptunes-adventure |
| Music Jingles (NES set) | Kenney | Sad, call, win, lose, hatch, evolve, death | https://kenney.nl/assets/music-jingles |
| Digital Audio | Kenney | Lights on and off, a training hit | https://kenney.nl/assets/digital-audio |

`sounds.txt` lists which file each sound is cut from (and any gain). `--only a,b` re-cuts just those
sounds, so a change doesn't need every pack unzipped. The 5 Chiptunes (Action),
Interface Sounds and UI Audio packs were looked at but nothing from them is used.

## Pipeline

    python3 tools/make_sounds.py --packs DIR      # unzipped packs -> sounds/src/*.wav (ffmpeg)
    python3 tools/make_sounds.py --image OUT.bin  # sounds/src -> the board's sounds image

`--packs` finds each file by name anywhere under DIR, converts it to 16 kHz mono, filters out the
low end the little speaker can't play (a first-order high-pass at 220 Hz, run twice; music is filtered round the loop
so the seam stays clean), trims silence off effects with a 6 ms fade, and levels effects to
-15 dB RMS and music to -17 dB, with peaks kept under -1 dBFS. The results in `src/` are kept in
the repo, so the image builds without the packs.

`--image` packs them into one file: effects as 16-bit PCM, music as 8-bit mu-law (half the size,
about 37 dB of signal to noise, which these square-wave tunes need; IMA ADPCM only managed about
15 dB). 36 sounds come to about 2.6 MB of the second app slot's 3 MB. `tools/build_amoled.sh`
builds it as `release/byteling-amoled18-sounds.bin`, flashed at 0x310000.

## Which sound plays when

The game doesn't call sounds itself: `soundFrame()` in `ui.cpp` compares each frame with the last
and asks for the sound of whatever changed. Menus: move, select, back. Care: two alternating chews
while it eats, refuse, happy, sad, petting, poop, clean, medicine, lights off and on, a call when it
starts calling, a gift. Training: the shot, then a hit or a miss; a tick per counted shake. Battles have their own set:
a VS sting as one starts, a release when the charge is let go, a heavier shot each round, then as
the shots land a hit (yours landed), a hurt (theirs did), both at once, or a whiff (both missed),
a knockout blast on the round that ends it, and a win or lose jingle. While an effect plays, music
ducks by about 7 dB. Life: a link chime, hatch,
evolve, death.

Music (off by default) loops while the pet is awake: one track on the home screen and menus,
another in the training games, the boss track in battles. *Battles* plays only the boss track, in
battles, and nothing anywhere else. It stops while the pet sleeps, at
hatching, evolving and death, and 0.6 s after the screen goes off.
