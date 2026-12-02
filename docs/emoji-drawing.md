# Emoji Drawing in MapDrawer 1.1.0

Press **Ctrl + Shift + Enter** to open the overlay. Click a pinned reaction or choose from **More**. The picker uses the Windows color emoji font; the green preview shows the actual minimap strokes, not an outline traced from that artwork. Click **Draw** to start the emoji or press **Esc** to cancel. Typing switches back to text mode and keeps your earlier text. Enter still submits text, but not an emoji.

To customize pins, open **More → Edit Pins**, click a slot, and choose a replacement. Already-pinned items swap positions. **Reset** restores the first six entries below. Pins use stable IDs, independent of calibration and the selected timing profile.

## Catalog and live reference timing

Balanced at the 217 × 218 minimap in a paused private Dota 2 lobby. Scheduled and actual times exclude selection. The first six are pinned by default. The captures were judged visually against the actual plans; the numbers are not an estimate of Dota's internal registration rate.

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
| 😏 | Smirk | `smirk` | 4 | 21 | 1.501 s | 1.723 s |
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

No catalog entries were removed. The initial Haha and Rolling laugh used short, open tear marks that resembled horns in the first captures. Closed droplets outside the cheek perimeter replaced those marks, and the two final forms were redrawn. Rolling laugh also has a tilted face and asymmetric eyes. The final vector designs use neither raster tracing nor artwork in the drawing plan.

## Verification scope

MapDrawer uses the 1.0.45 text planner and engine unchanged, including the 48/37 ms pen-up safeguards. The color picker uses the Windows color font stack, requiring no downloads. The picker is tested on the current Windows host and the original private lobby; other font revisions, exclusive fullscreen, Parsec and DeskIn were not directly tested. Externally injected events are still admitted unless they carry MapDrawer's own event tag.

Emoji glyphs with fine details can vary at compact scales because of the game’s visible-ink behavior. One emoji is supported per draw; there is no mixed text/emoji composition.
