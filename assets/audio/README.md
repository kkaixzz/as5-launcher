# AS5 audio

Every file in this folder is original and was made for AS5. Nothing here is
sampled from, or modelled on, any console maker's sounds. All of it is
synthesised by `tools/gen_audio.py` (additive and FM synthesis, filtered noise,
envelopes and a seeded convolution reverb), so it is reproducible: running the
script again writes byte-identical files.

Format: 16-bit PCM WAV at 48 kHz. Interface sounds are mono; the start-up
sound, power sound and ambient music are stereo.

| File | Use | Length |
|---|---|---|
| boot/as5_boot.wav | AS5 audio logo: rising pad, the A, E, F# motif, shimmer | 5.0 s |
| boot/boot_ambience.wav | Soft bed under the account screen | 8.0 s |
| nav/move.wav | Focus moves | short tick |
| nav/select.wav | Confirm | short |
| nav/back.wav | Back | short |
| nav/tab.wav | Tab switch | short |
| system/menu_open.wav | Overlay opens | short |
| system/menu_close.wav | Overlay closes | short |
| system/notification.wav | Notification | short |
| system/error.wav | Something failed | short |
| system/success.wav | Something worked | short |
| system/login.wav | Signing in | short |
| system/logout.wav | Signing out | short |
| system/power_off.wav | Standby | 3.2 s |
| ambient/ambient_1.wav | Menu music "Low Orbit", seamless loop | 64 s |
| ambient/ambient_2.wav | Menu music "Night Shift", seamless loop | 56 s |

Regenerate: `pip install numpy` then `python3 tools/gen_audio.py`.
The CI build regenerates any file that is missing.
