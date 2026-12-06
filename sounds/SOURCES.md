# Sound sources (AMOLED-1.8 speaker)

Everything here is **CC0**: free to use, change and ship in releases with no credit required.
CC0 was the only licence considered, so the firmware and release binaries stay free of
licensing obligations. Credit lines are listed anyway, as a courtesy.

None of these files are in the repo yet. The picks below are made by name and category, not by
ear, so audition them before they're committed.

## Packs

| Pack | Author | What it's for | Where |
|---|---|---|---|
| The Essential Retro Video Game Sound Effects Collection (512 sounds) | Juhani Junkala (SubspaceAudio) | Most game sound effects. 44.1 kHz 16-bit mono WAV at -6 dB; files with "loop" in the name loop seamlessly | https://opengameart.org/content/512-sound-effects-8-bit-style |
| 4 Chiptunes (Adventure) | Juhani Junkala | Light, seamless loops: home screen and minigames | https://opengameart.org/content/4-chiptunes-adventure |
| 5 Chiptunes (Action) | Juhani Junkala | Battle music | https://opengameart.org/content/5-chiptunes-action |
| NES Shooter Music (5 tracks, 3 jingles) | SketchyLogic | More battle loops, plus stings | https://opengameart.org/content/nes-shooter-music-5-tracks-3-jingles |
| Music Jingles (85 jingles: 17 tunes x 5 instruments) | Kenney | Evolve, win, lose, hatch, death. Use the NES / 8-bit set | https://kenney.nl/assets/music-jingles |
| Digital Audio (60 sounds) | Kenney | Power-ups and zaps for battles and training | https://kenney.nl/assets/digital-audio |
| Interface Sounds (100) and UI Audio (50) | Kenney | Menu clicks if the 512 pack's feel too harsh | https://kenney.nl/assets/interface-sounds, https://kenney.nl/assets/ui-audio |

Credit (optional): "Sound effects and music by Juhani Junkala (CC0), Kenney.nl (CC0) and
SketchyLogic (CC0)."

## Event map (first picks to audition)

Paths are from the 512 pack unless marked. Try a few numbers from each run and keep the one
that fits.

| Game event | Candidate |
|---|---|
| Menu move / select / back | `Menu Sounds/sfx_menu_move1-5`, `sfx_menu_select1-5`, `Pause Sounds/sfx_sounds_pause*_out` |
| Bar icon tap | `Simple Bleeps/sfx_sounds_Blip1-11` |
| Eating (one per chew frame) | `Simple Bleeps/sfx_sounds_Blip*`, short and alternating like old vpets (the pack has no chewing sounds) |
| Refuses food / error | `Negative Sounds/sfx_sounds_error1-15`, `sfx_sounds_negative1-2` |
| Happy / petted / praised | `Positive Sounds/sfx_sounds_powerup1-18` (the short ones), `High Pitched Sounds/sfx_sounds_high1-7` |
| Poop appears | `Impacts/sfx_sounds_impact1-15` (soft ones) |
| Clean (flush) | `Movement/Portals and Transitions/sfx_movement_portal1-6` |
| Medicine / shot | `Interactions/sfx_sounds_interaction1-26` |
| Lights off / on | `Weird Sounds/sfx_sound_shutdown1-2` / `sfx_sound_poweron` |
| Calling for attention | `Alarms/sfx_alarm_loop1-8` (play once, not looped) |
| Sick | `Low health Alarms/sfx_lowhealth_alarmloop1-7` (once) |
| Gift received / sent | `Coins/sfx_coin_double1-7` |
| Training: charging / hit the mark / missed | Kenney Digital Audio power-ups / `sfx_sounds_fanfare1` / `sfx_sounds_error*` |
| Battle: shot / hit / dodge | `Weapons/Lasers/sfx_wpn_laser1-12` / `Simple Damage Sounds/sfx_damage_hit1-10` / `Jumping and Landing/sfx_movement_jump*` |
| Battle won / lost | Kenney jingles, NES set (the up and down ones) |
| Link found / connected | `Simple Bleeps/sfx_sounds_Blip*` then `Coins/sfx_coin_single*` |
| Egg hatches | `Fanfares/sfx_sounds_fanfare2-3` |
| Evolves | `sfx_movement_portal*` into a Kenney NES jingle |
| Dies | A slow Kenney jingle. Leave out the 512 pack's death screams on a pet. |
| Music | Adventure loops on the home screen (with an off switch), Action / NES Shooter loops in battle |

## On the board

- **Format:** 16 kHz mono. Effects as 16-bit PCM; music as IMA ADPCM (4:1), about 0.5 MB per
  minute. The ES8311 plays it over I2S. The speaker amplifier (GPIO 46, held low now) is
  switched on only while something plays.
- **Storage:** the app partition has about 400 KB left, so sounds go on the 9 MB FAT partition
  that custom sprites already use (or the SD card). About 25 effects come to roughly 400 KB, and
  four one-minute loops in ADPCM to about 2 MB.
- **Battery:** music keeps the codec, amplifier and decoding running. It should be off by
  default, or only play in battles and minigames.
