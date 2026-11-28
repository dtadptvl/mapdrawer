# Third-Party Acknowledgments & Algorithmic References

This project is an original native C++17 / Win32 implementation. During design and engineering, the following open-source repositories were studied for technique inspiration (without copying runtime dependencies or porting entire codebases):

- **Gnomee1337/dota-draw-text-on-minimap** (MIT License, Copyright (c) 2024 Gnome)
  - Referenced for Dota 2 minimap `Ctrl + Left-Drag` mechanics and compact geometric glyph layout insights.
- **Hikillme/MuteArt-Dota-2** (MIT License, Copyright (c) 2026 Hikillme)
  - Referenced for Dota 2 input timing constraints, focus-loss cancellation patterns, and non-coalesced `SendInput` mouse motion insights.
- **abey79/vpype** (MIT License, Copyright (c) 2019-2022 Antoine Beyeler & Contributors) & **plottertools/vpype-js** (MIT License, Copyright (c) 2026 Maks Surguy & Contributors)
  - Referenced for Douglas-Peucker polyline simplification (`linesimplify`), endpoint-touching stroke merging (`linemerge`), and greedy nearest-neighbor + 2-opt stroke ordering (`linesort`).
- **Vxiey/Image-Draw-Bot**
  - Referenced for `MOUSEEVENTF_MOVE_NOCOALESCE` drag delivery and input-guard patterns.
- **freely322/dota2-text-to-minimap**
  - Referenced for non-activating in-game overlay behavior and keyboard interception patterns.
- **msurguy/stroke-font-studio** (MIT License, Copyright (c) 2026 Maksim Surguy)
  - Referenced for single-stroke geometric font design principles (such as Routed Gothic proportions).
