# AS5 audio

Every file in this folder is original and was made for AS5. Nothing here is
sampled from, or copied from, any console maker or other launcher. All of it is
synthesised (additive and FM synthesis, filtered noise, envelopes and a seeded
convolution reverb), so it is reproducible.

Format: 16-bit PCM WAV at 48 kHz. Interface sounds are mono; the start-up
sound, power sound and ambient music are stereo.

| File | Use | Made by |
|---|---|---|
| boot/as5_boot.wav | AS5 audio logo: rising pad, the A, E, F# motif, shimmer (5.0 s) | gen_audio.py |
| boot/boot_ambience.wav | Soft bed under the account screen (8.0 s) | gen_audio.py |
| nav/move.wav | Focus moves | gen_ui_sounds.py |
| nav/select.wav | Confirm | gen_ui_sounds.py |
| nav/back.wav | Back | gen_ui_sounds.py |
| nav/tab.wav | Tab switch | gen_ui_sounds.py |
| system/menu_open.wav | Overlay opens | gen_ui_sounds.py |
| system/menu_close.wav | Overlay closes | gen_ui_sounds.py |
| system/notification.wav | Notification | gen_audio.py |
| system/error.wav | Something failed | gen_audio.py |
| system/success.wav | Something worked | gen_audio.py |
| system/login.wav | Signing in | gen_audio.py |
| system/logout.wav | Signing out | gen_audio.py |
| system/power_off.wav | Standby (3.2 s) | gen_audio.py |
| ambient/ambient_1.wav | Menu music "Low Orbit", seamless loop (64 s) | gen_audio.py |
| ambient/ambient_2.wav | Menu music "Night Shift", seamless loop (56 s) | gen_audio.py |

The CI build runs `tools/gen_ui_sounds.py` every time, so the PKG has its
versions. The six files committed here are still the older ones; run
`pip install numpy` and `python3 tools/gen_ui_sounds.py` to hear the new ones.
Any other missing file is regenerated with `tools/gen_audio.py`.
