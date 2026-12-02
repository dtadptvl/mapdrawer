# Emoji Drawing in MapDrawer 1.1.1

Press **Ctrl + Shift + Enter** to open the overlay in Type message. **Right** focuses the first pin, **Down** focuses the fourth, and **Left** focuses More. Enter draws the focused emoji, or opens the library when More is focused. The library starts on Like; use arrows to move and a distinct Enter press to draw. **Up** above the first grid row closes the library and returns to More. **Up** from the pinned row returns to text. Typing resumes your previous text, and **Esc** cancels. Mouse selection and **Draw** still work.

To customize pins, open **More → Edit Pins**, click a slot, and choose a replacement. Already-pinned items swap positions. **Reset** restores the first six entries below. Pins use stable IDs, independent of calibration and the selected timing profile.

## Catalog and live reference timing

Balanced at the 217 × 218 minimap in a paused private Dota 2 lobby. Scheduled and actual times exclude selection. The first six are pinned by default. Measurements for unchanged designs are from 1.1.0; Bullseye was measured in 1.1.1.

| Emoji | Name | ID | Strokes | Vertices | Scheduled | Live median |
|---|---|---|---:|---:|---:|---:|
| 👍 | Like | `like` | 2 | 15 | 1.078 s | 1.246 s |
| 👎 | Dislike | `dislike` | 2 | 15 | 1.078 s | 1.242 s |
| ❤️ | Love | `love` | 1 | 13 | 0.865 s | 0.994 s |
| 😂 | Haha | `haha` | 6 | 40 | 2.639 s | 3.005 s |
| 😢 | Sad | `sad` | 5 | 29 | 1.990 s | 2.285 s |
| 😡 | Angry | `angry` | 4 | 27 | 1.888 s | 2.154 s |
| 😮 | Wow | `wow` | 4 | 26 | 1.730 s | 1.988 s |
| 😀 | Grinning | `grinning` | 4 | 24 | 1.695 s | 1.954 s |
| 😉 | Wink | `wink` | 4 | 23 | 1.630 s | 1.864 s |
| 😎 | Cool | `cool` | 4 | 35 | 2.337 s | 2.658 s |
| 😍 | Heart eyes | `heart-eyes` | 4 | 44 | 2.469 s | 2.782 s |
| 😘 | Kiss | `kiss` | 5 | 38 | 2.399 s | 2.751 s |
| 😭 | Sobbing | `sobbing` | 6 | 31 | 2.253 s | 2.590 s |
| 🤣 | Rolling laugh | `rofl` | 6 | 40 | 2.631 s | 3.006 s |
| 😐 | Neutral | `neutral` | 4 | 19 | 1.399 s | 1.603 s |
| 🎯 | Bullseye | `bullseye` | 4 | 27 | 1.848 s | 2.113 s |
| 😴 | Sleeping | `sleepy` | 5 | 30 | 2.120 s | 2.439 s |
| 😅 | Sweat smile | `sweat` | 5 | 33 | 2.299 s | 2.654 s |
| 💀 | Skull | `skull` | 6 | 32 | 2.335 s | 2.775 s |
| 🔥 | Fire | `fire` | 2 | 22 | 1.449 s | 1.829 s |
| 💔 | Broken heart | `broken-heart` | 2 | 20 | 1.411 s | 1.666 s |
| ✅ | Check | `check` | 1 | 3 | 0.321 s | 0.382 s |
| ❌ | Cross | `cross` | 2 | 4 | 0.510 s | 0.615 s |
| ❓ | Question | `question` | 2 | 11 | 0.728 s | 0.846 s |
| ❗ | Exclamation | `exclamation` | 2 | 4 | 0.428 s | 0.492 s |
| ⚠️ | Warning | `warning` | 3 | 8 | 0.867 s | 1.024 s |
| ⭐ | Star | `star` | 1 | 11 | 0.896 s | 1.041 s |
| ⚡ | Lightning | `lightning` | 1 | 8 | 0.666 s | 0.772 s |
| 💯 | Hundred | `hundred` | 5 | 25 | 2.044 s | 2.347 s |
| 💤 | Zzz | `zzz` | 3 | 12 | 1.108 s | 1.304 s |

Bullseye replaces Smirk, which was hard to distinguish from the other faces on the minimap. The target uses two concentric polygonal rings and an inward arrow. The final build took 2.113 s on the reference left minimap and 2.118 s on the 254 × 254 right minimap, one timed draw at each size. Saved Smirk pins are migrated in place. The other 29 geometries are unchanged. Selection uses Windows color emoji; drawing uses separate handcrafted strokes.

## Verification scope

MapDrawer uses the 1.0.45 text planner and engine unchanged, including the 48/37 ms pen-up safeguards. The color picker uses the Windows color font stack, requiring no downloads. The picker is tested on the current Windows host and the original private lobby; other font revisions, exclusive fullscreen, Parsec and DeskIn were not directly tested. Externally injected events are still admitted unless they carry MapDrawer's own event tag.

Emoji glyphs with fine details can vary at compact scales because of the game’s visible-ink behavior. One emoji is supported per draw; there is no mixed text/emoji composition.
