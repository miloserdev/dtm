# dtm — Pass 1 Audit

**Date:** 2026-12-01
**Scope:** full repository (`src/`, `include/`, `tests/`, `configs/`, `protocols/`, `CMakeLists.txt`)
**Mode:** Pass 1 was a read-only audit. Pass 2/3 decisions, code changes, and verification are recorded in §9; the Pass 1 findings below describe the state before those changes.
**Verification performed in Pass 1:** existing CTest suite executed: **8/8 passed**. One temporary ASan/UBSan probe harness was compiled outside the repository (`/tmp`) to check terminal parsing; it confirmed the OSC signed-overflow issue and found no Critical default-path memory-safety defect in the core.

---

## 1. Executive Summary

`dtm` is a ~13 kLOC C11 terminal emulator with a clean core idea:

- terminal state is a grid + VT parser + PTY;
- panes are providers behind a view vtable;
- rendering is a backend-neutral command buffer (`DtmScene`);
- SDL3 and fbdev are replaceable backends;
- configuration and VSCode-derived themes are data-driven.

The strongest parts are the `grid → vt → terminal` separation, the provider/backend vtables, the scene abstraction, and the existing unit tests for the terminal core. Those boundaries are good and should be preserved.

The main problems are not in the terminal algorithm; they are in **lifecycle and configuration semantics**:

1. `app.c` is a 3150-line god file owning UI, input, palette, pane lifecycle, themes, fonts, config reload, and demos.
2. Configuration is both persisted schema and runtime state; the `colors` block is silently overwritten by themes, and live reload is additive rather than a true replacement.
3. Several fixed-size arrays (128 panes/PTYs, unchecked traversal stacks) can silently freeze or corrupt the UI with deep pane trees.
4. Child-process reaping and PTY backpressure are incomplete.
5. Long-session font/texture caches can leak; full-frame redraw runs continuously even when idle.
6. Tests are few, environment-coupled, and do not cover `app.c` or the backends.

There is **one confirmed protocol-level Critical defect** in the optional older-KWin blur fallback, and several High-severity reachable correctness/leak issues. No confirmed Critical memory-safety defect exists in the default SDL/Wayland path.

---

## 2. Current Architecture

### 2.1 Repository layout

| Path | Purpose |
|---|---|
| `include/dtm/` | Public-ish headers for core modules, config/theme, views, scene, backend |
| `src/grid.c` | Cell grid, ring scrollback |
| `src/vt.c` | Byte-level VT/UTF-8 parser |
| `src/terminal.c` | Terminal semantics, modes, SGR, key/mouse encoding, text extraction |
| `src/pty.c` | `forkpty`, non-blocking master, write queue |
| `src/layout.c` | Tabs and binary pane tree |
| `src/keys.c` | Keybinding parser/matcher |
| `src/app.c` | Application state, event loop, UI, palette, config reload, drag/drop |
| `src/view.c` / `view_terminal.c` / `view_image.c` | Pane provider registry and implementations |
| `src/scene.c` / `font.c` | Draw-command buffer, FreeType/fontconfig glyph cache |
| `src/config.c` / `theme.c` | JSON config, VSCode theme loader, persistence |
| `src/commands.c` | args_dispatcher command tree, palette metadata, stdout capture |
| `src/backend*.c` | Backend vtable, SDL3/X11/Wayland/KMSDRM, fbdev/evdev |
| `protocols/*.xml` | Generated Wayland blur protocols |
| `tests/` | Eight unit-style test binaries |
| `configs/` | Runtime config and VSCode theme include chain |
| `examples/` | Reference repositories (Tilix, Alacritty, Zellij), not built |

External dependencies: cJSON, SDL3, FreeType, fontconfig, libpng, xkbcommon, libutil, optional `wayland-client` + `wayland-scanner`, and the external header-only `../args_dispatcher/src/args.h`.

### 2.2 Runtime layers

```text
main.c
  └─ DtmConfig (stack-owned by main)
      └─ app.c: App (state + orchestration)
          ├─ DtmLayout: DtmTab*[] → binary DtmPane tree
          │    └─ leaf->data = PaneRt
          │         ├─ DtmPaneView (vtable)
          │         │    ├─ view_terminal.c → DtmTerminal → DtmVt → DtmGrid
          │         │    │                    └─ DtmPty → forkpty/child shell
          │         │    └─ view_image.c → decoded RGBA
          │         └─ DtmViewHost callbacks (redraw/title/bell/clipboard/activity)
          ├─ DtmKeys (parsed keybindings)
          ├─ DtmScene (per-frame rect/clip/glyph/image commands)
          ├─ DtmFont terminal + DtmFont UI
          └─ DtmBackend (vtable) → SDL3 or fbdev
```

### 2.3 Module responsibilities and seams

- **grid**: passive storage. `DtmGrid` owns a ring of `DtmLine`s. `DtmLine` owns `DtmCell[]`.
- **vt**: parser only. Calls `DtmVtHost` callbacks; owns no terminal policy.
- **terminal**: owns `main`/`alt` grids, cursor, margins, modes, tab stops, title buffer; interprets parser callbacks.
- **pty**: owns master fd, child pid, write queue; exposes read/write/flush/resize/eof.
- **layout**: owns all `DtmTab`/`DtmPane` allocations; `pane->data` is app-owned.
- **views**: registry (`dtm_views_register/create`) + vtable. `DtmPaneView` currently mixes generic view operations with terminal-only `fd/pump/flush/dead`.
- **scene/font**: `DtmScene` stores borrowed font/image pointers valid for the current frame. `DtmFont` owns FreeType faces and a per-font glyph cache.
- **backend**: flat vtable; `SDL` backend handles X11/Wayland/KMSDRM; `fbdev` is separate. Backend borrows the app's terminal font.
- **config/theme**: `DtmConfig` is both parsed user schema and runtime values; `DtmTheme` is a resolved color set.
- **commands**: static `args_dispatcher` tables translated into action strings; palette is static metadata.

### 2.4 Initialization and shutdown

1. `main` parses CLI, sets locale, loads config, applies `--backend`, calls `dtm_app_run`.
2. `app_init`: zero `App`, init layout/scene/views/keys, load both themes, apply active theme, create/init backend, load both fonts, create initial tab, apply demo/self-test environment hooks, relayout.
3. Event loop: backend wait/poll → input dispatch → PTY poll/pump/flush/dead cleanup → resize → animate → config mtime check/reload → build scene/present.
4. Shutdown: destroy every `PaneRt`/view (closing PTYs), free layout, keys, scene, backend, then both fonts. `DtmConfig` is freed by `main`.

### 2.5 Configuration/theme flow

- Input: cJSON parse into a `DtmConfig`; absent fields keep defaults; values are clamped.
- Theme: VSCode JSON `include` chain applied recursively, then `type`, `colors`, terminal ANSI mapping.
- Apply: `dtm_config_apply_theme` copies theme colors into the live config, **overwriting** `colors.bg/fg/cursor/selection/palette/tabbar/border`; only background alpha is preserved.
- Persist: only `window.show_tab_bar/show_status_bar/show_view_names` are writable through `dtm_config_save_visibility`. It re-serializes the whole JSON to a predictable temp file, fsyncs, then renames.
- Watch: 250 ms stat compare of `source_path` mtime/nsec; reload re-parses over a clone of the live config.

### 2.6 Build and tests

- `dtm_core` static library contains terminal/grid/vt/pty/layout/keys/font/scene/views/commands/config/theme.
- `dtm` executable contains `main/app/backend*` and optional generated Wayland protocol sources.
- Optional Wayland blur is compiled only when `wayland-client` and `wayland-scanner` are found.
- Eight CTest binaries pass today. No sanitizer target, CI, install rules, formatter, fuzzer, or coverage target exists.

---

## 3. Findings

Severity means impact in the current codebase, not exploitability rating.

### Critical

#### C-01 — Older-KWin blur protocol XML uses wrong request order and wrong destructor
**Location:** `protocols/org-kde-kwin-blur.xml:25-38`, used by `src/backend_sdl.c:~370-375`
**Status:** Confirmed against upstream plasma-wayland-protocols.

Upstream declares `commit` (opcode 0), `set_region` (opcode 1), `release` (`type="destructor"`, opcode 2). This repo declares `set_region` first, `commit` second, and `release` as a non-destructor request. The generated client therefore marshals the wrong opcodes when the fallback KWin blur manager is used. On Plasma 5/older KWin, creating blur can send a `wl_region` object for a no-argument request, producing a protocol error and disconnecting the client.

**Fix:** Replace the XML with upstream ordering and `release type="destructor"`; regenerate and test with the fallback path.

### High

#### H-01 — Directional pane focus actions are all no-ops
**Location:** `src/app.c:1168-1169`
**Status:** Confirmed.

The code reads the direction from `action[12]`, but `"pane.focus_left"` etc. have the direction at index 11. `action[12]` is `e/i/p/o`, so `dx` and `dy` are both zero; `dtm_layout_focus_dir` does nothing. Default `Alt+Arrows` and `h/j/k/l` in pane mode are dead. `pane.resize_*` correctly uses index 12.

**Fix:** read `action[11]`, and add an action-dispatch regression test.

#### H-02 — Terminal resize loses bottom rows/cursor and is not atomic
**Location:** `src/terminal.c:870-893`, `src/grid.c:100-131`
**Status:** Confirmed.

`dtm_grid_resize` copies visible rows from the top, so shrinking a terminal keeps top rows, discards bottom rows (including the cursor line), and clamps the cursor upward. Growing appends blanks at the bottom. A normal terminal resize should anchor the bottom and move removed top rows into scrollback. Also, `main` is resized before `alt`; if the second resize fails, the terminal is left with inconsistent dimensions and the callers ignore the result.

**Fix:** anchor bottom/cursor, preserve history, make resize all-or-nothing, propagate failure.

#### H-03 — PTY children are routinely left as zombies
**Location:** `src/pty.c:60-74`
**Status:** Confirmed by temporary probe (child still `Z` after close).

`dtm_pty_close` kills only the direct pid with SIGHUP and calls `waitpid(..., WNOHANG)` once. If the child ignores SIGHUP or exits slightly later, it is never reaped. There is no SIGCHLD handler or periodic reap. Repeated tab/pane closes can exhaust PIDs.

**Fix:** implement a reaper/supervisor, kill the process group if appropriate, wait with timeout then SIGKILL, and reap on all error paths.

#### H-04 — PTY input is silently lost under backpressure
**Location:** `src/pty.c:129-144`, callers in `src/view_terminal.c`
**Status:** Confirmed.

When `wlen + n > 1 MiB`, new bytes are skipped but the function still returns `n` as success. A large paste can silently be truncated, potentially including only the opening half of a bracketed paste (`\x1b[200~` without `201~`), which corrupts subsequent input.

**Fix:** enqueue as much as fits and return accepted bytes, block/drain, or reject with a visible error; never report unqueued bytes as written.

#### H-05 — `colors` in `dtm.json` is effectively dead
**Location:** `src/app.c:2810-2817`, `src/config.c:894-918`
**Status:** Confirmed.

After config load, `app_set_theme` always calls `dtm_config_apply_theme`, which replaces `bg/fg/cursor/selection/palette/tabbar/bg/border` with the resolved VSCode theme. Only background alpha survives. User edits to `colors.*` are silently ignored whenever a theme resolves. This makes a whole advertised config section misleading.

**Fix:** decide and document precedence: explicit `colors` overrides after theme, or remove the section and expose only supported overrides. Prefer a separate resolved-theme/runtime-style object.

#### H-06 — Live reload is additive, not a replacement
**Location:** `src/config.c:595-622`, `src/config.c:129-151`
**Status:** Confirmed.

`dtm_config_reload` clones the current config and parses on top of it. Removed JSON keys keep old values; removed or changed keybindings persist because `keybinds_upsert` only adds/updates. Defaults are never re-applied. The UI therefore cannot distinguish "not present" from "keep old".

**Fix:** parse into a fresh defaults-based config; merge only where intentional; define a versioned schema and a replace policy for arrays.

#### H-07 — Pane/PTY capacity limits silently freeze or corrupt the UI
**Location:** `src/app.c:770-785`, `1299-1311`, `2532-2557`, `3036-3051`; `src/layout.c:369-378`, `554-566`; `src/layout.c:15-22`
**Status:** Confirmed code-level; reachable by repeated splits.

- PTYs beyond 128 are never polled.
- `app_build_scene` silently stops drawing/leaves at 128.
- `pane_at`, `app_build_scene`, `active_pane_number`, tab close and shutdown push into fixed stacks without bounds checks; a deep chain can write past the stack.
- `dtm_layout_each_leaf` silently drops subtrees when its 256 stack is full.
- `pane_free_tree`, `collect_leaves`, `dtm_layout_focus_dir` are recursive with no depth guard.

**Fix:** dynamic/iterative traversals with explicit limits and diagnostics; forbid or gracefully reject excessive splits; never silently truncate.

#### H-08 — Glyph and texture caches can leak or render blank
**Location:** `src/font.c:145-163`, `284-299`; `src/backend_sdl.c:586-635`
**Status:** Confirmed.

- The font cache has a fixed 8192 slots and no eviction. When full, new glyphs are freed and `dtm_font_glyph` returns `NULL`; cells render blank.
- Lookup probes only 64 slots while insertion probes the full table. Keys beyond 64 probes are re-rendered every call; when insertion finds the same key it overwrites the old bitmap.
- The SDL glyph texture cache has the same lookup/insertion asymmetry. On a miss it creates a texture; if the table is full the texture is not stored and leaks each frame. If `SDL_CreateTexture` fails, the slot is still marked used with `tex=NULL`, permanently hiding that glyph.
- Image textures remain until FIFO eviction, including after the ImageView is destroyed.

**Fix:** bounded LRU/clock eviction, consistent probe ranges, destroy replaced textures, do not cache NULL, and clear per-image textures on view destruction.

#### H-09 — Scrollback is allocated eagerly and is extremely large per pane
**Location:** `src/grid.c:42-67`; config clamp `src/config.c:435`
**Status:** Confirmed.

Every grid allocates `rows + scrollback` lines immediately, each with a separate `malloc`. Default `10000` scrollback at 80 columns is roughly 16 MiB per pane before any output; 200k scrollback at 200 columns approaches ~760 MiB per pane. Multiple tabs/panes multiply this. Resize allocates a full second grid and copies history.

**Fix:** lazy allocation or a contiguous cell arena with a row-index ring; cap total memory; avoid full-grid rebuild on resize.

#### H-10 — Idle UI rebuilds and presents at ~60 fps
**Location:** `src/app.c:3140`
**Status:** Confirmed.

`if (app.dirty || now - last_present >= 0.016)` rebuilds the full scene and presents every frame even when nothing animates. `dirty` is effectively advisory. The backend also has VSync enabled and an 8 ms wait. This costs CPU/GPU/battery continuously; fbdev redraws the whole canvas in software.

**Fix:** introduce animation/dirty categories (cursor blink, marquee, status sprite), only redraw when needed; separate the event wait from the frame clock.

#### H-11 — fbdev framebuffer mapping trusts driver-reported geometry
**Location:** `src/backend_fbdev.c:575-584`, `258-295`
**Status:** Potential (driver-dependent).

`mmap` length is `fix.smem_len`, but `blit` writes `line_length * yres` bytes and 24 bpp assumes BGR byte order, ignores channel offsets, and casts rows to `uint32_t*`. A driver reporting `smem_len < line_length*yres` yields out-of-bounds writes; packed/offset 24/32 bpp or panned buffers are rendered incorrectly. `xoffset/yoffset` are ignored.

**Fix:** validate mapping against stride × height, respect channel offsets/line padding, use byte-wise stores for unaligned rows, implement panning or reject unsupported layouts.

### Medium

#### M-01 — Terminal protocol correctness gaps
**Locations:** `src/vt.c:84-126`; `src/terminal.c:780-783`, `625-627`, `35-59`, `61-139`, `654-656`, `1200-1205`; `src/view_terminal.c:371-377`
**Status:** Mostly confirmed by targeted probes.

- Overlong UTF-8 sequences (e.g. `E0 82 80`) are accepted by `vt.c`; the shared `dtm_utf8_decode` in `common.h` has the same weakness. Enforce per-length minimum codepoints.
- OSC numeric code accumulation uses signed `int`; a very long digit string overflows (UBSan confirmed). Use `size_t`, cap digits, reject oversized codes.
- `CSI 3J` clears scrollback but leaves `view_offset` stale; renderer clamps while selection/cursor logic does not.
- `ESC 7/8` and 1048 save one cursor state globally, not per main/alt screen.
- Erase/insert/delete operations split wide-cell pairs.
- `CSI n S`/`T` loops `n` times; `terminal.c` allows 999999, causing a multi-second UI freeze (probe ~1.5 s). Clamp to available rows/history and rotate in bulk.
- Mouse mode 1002/1003 is stored but motion is never forwarded to the PTY.
- Selection coordinates are bottom-relative and are not rebased on output/resize/alt-screen changes.

#### M-02 — Vertical pane resize is one-directional
**Location:** `src/layout.c:473-483`
**Status:** Confirmed.

For `DTM_SPLIT_Y`, only “grow” cases set `delta`: a top pane cannot shrink upward and a bottom pane cannot shrink downward. The early `return` also prevents searching ancestors, so some resize keys do nothing. Tests cover only grow-up.

#### M-03 — Divider hit-testing/dragging disagrees with layout when view names are enabled
**Location:** `src/app.c:424` (`gap_y = gap + half`), `2344-2438`, `1364-1365`; `src/layout.c:326-333`
**Status:** Confirmed.

Layout computes vertical gaps with extra title half-height, but drag/hit/cursor code still passes `cfg->gap`. `dtm_layout_drag_divider` uses `rect.h - gap`, so horizontal divider drags land off the pointer and repeated drags drift.

**Fix:** pass a single `DtmGaps{gap_x,gap_y}` or title inset through compute, hit-test, drag, and cursor logic.

#### M-04 — Mouse drag ignores button identity and can strand PTY mouse state
**Location:** `src/app.c:2386-2466`
**Status:** Confirmed by inspection; requires two-button interaction.

Any release while `DRAG_DIVIDER`/`DRAG_PANE` cancels the drag. A second button press during a divider drag is forwarded to the pane; its release is consumed by the drag branch, leaving the application with a stuck button. `mouse_view` also survives tab switches.

#### M-05 — SDL input/translation gaps
**Location:** `src/backend_sdl.c:95-174`, `461-462`
**Status:** Confirmed.

- Non-printable SDL keycodes are returned raw above `0xA0`; modifier/media keycodes are `0x40000000|scancode`, so they can be emitted as junk XKB keysyms instead of being ignored or mapped.
- Text input is copied into `char text[64]` with `snprintf`, truncating long IME/paste text possibly mid-UTF-8.
- The event queue drops silently at 512 entries.
- `be->scale` is set once; display-scale changes (moving between HiDPI monitors) do not update font pixels.
- `SDL_SetRenderVSync`, `StartTextInput`, cursor creation, texture updates and present errors are largely unchecked.
- RENDER_DEVICE_LOST has no recovery; cached textures would dangle.
- `strdup` results for screenshot paths are unchecked.

#### M-06 — Config persistence and watcher weaknesses
**Location:** `src/config.c:624-780`, `src/app.c:3104-3137`
**Status:** Confirmed/potential.

- `dtm_config_save_visibility` uses a predictable `<path>.tmp.<pid>` with `fopen` (no `O_EXCL`), follows a symlinked path by replacing the link, does not preserve mode/owner, does not fsync the directory, and can overwrite a concurrent editor's changes.
- Only three booleans are writable; theme toggle, view names, blur, opacity, fonts, and `theme.active` have no save action.
- Deleted config files are never detected (`stat` failure returns false), so fallback/reload stops.
- `source_path[512]`/theme path truncation can make longer paths un-reloadable.
- `(int)`/`(float)` casts of arbitrary JSON doubles before clamping are undefined for out-of-range values; validate finite/range first.
- Implicit discovery with an invalid file returns defaults with no `source_path`, so live reload is silently disabled.
- Config parsing permits trailing garbage (`cJSON_ParseWithLengthOpts(..., false)`); theme parsing does not.
- Reload does not apply backend, window size/decorations, PTY `TERM`, or `glow_radius` (the SDL backend caches it at init). It always recreates both fonts and themes, even when unchanged.

#### M-07 — Theme loader edge cases
**Location:** `src/theme.c:242-306`, `src/app.c:2810-2817`
**Status:** Confirmed/potential.

- Include cycles are only stopped by depth 8; no visited set. Failed includes are warning-only and leave partial colors.
- The app chooses `dark` from its requested flag, not `theme.is_light`; a mislabelled theme gets wrong light/dark handling.
- Contrast correction is applied only for light themes and only to terminal foreground/palette, not cursor, selection, borders, tab/status colors or the resolved UI theme.
- `dtm_theme_load_vscode` reaches `snprintf(err,...)` without a NULL guard on the empty-path branch (internal callers pass a buffer, so potential API-contract issue).
- Theme includes accept absolute/`../` paths; acceptable for a trusted config, but should be documented.

#### M-08 — Image provider has no resource limits
**Location:** `src/view_image.c:20-50`
**Status:** Confirmed/potential.

`PNG_IMAGE_SIZE`/libpng can accept very large dimensions; allocation is not capped, and `(int)` truncation of dimensions can produce negative/invalid geometry. A malicious or accidental huge PNG can exhaust memory. The scene stores the decoded pointer as borrowed; correctness relies on build/present being adjacent.

#### M-09 — Command capture can deadlock and truncates
**Location:** `src/commands.c:468-516`
**Status:** Potential.

`args_dispatch` writes to a pipe while nothing reads it; stdout is drained only after dispatch. Output larger than the pipe buffer blocks the UI. `dup2` results and read errors are not handled, and capture is capped at 8 KiB with a 2 KiB filtered output.

#### M-10 — Test and build portability gaps
**Location:** `CMakeLists.txt`, `tests/`
**Status:** Confirmed.

- No tests for `app.c`, backends, PTY lifecycle, config save/reload semantics, glyph-cache saturation, or >128 panes.
- `test_config` asserts values from the live `configs/dtm.json` (font family/color values), so user config edits break tests; it does not test built-in defaults.
- `test_view` depends on `/usr/share/pixmaps/com.visualstudio.code.oss.png` and skips image coverage if missing.
- `test_font` depends on host fonts; `test_theme` depends on repository theme files.
- `args_dispatcher` is outside the repository and required via a relative path; no version pin, fetch, or vendoring.
- SDL3 is required even for a fbdev-only build; `backend_fbdev.c` includes `<linux/fb.h>` unconditionally, so the build is Linux-only in practice.
- No install rules, CI, sanitizer targets, fuzzing, `-Werror`, `-Wconversion`, or `-Wshadow`; `-Wno-missing-field-initializers` can hide initialization bugs.
- Generated Wayland headers have no explicit `OBJECT_DEPENDS`/file-set dependency on `backend_sdl.c`; parallel clean builds can race.
- Existing default flags hide some conversions in SDL/fbdev backends.

### Lower-priority findings

- `dtm_config_load` called twice on the same `DtmConfig` leaks the previous keybind array; document/initialize ownership.
- If default keybind allocation fails, `nkeybinds` remains nonzero with `keybinds == NULL`; a later reload can `memcpy` from NULL (OOM-only).
- `dtm_theme_load_vscode`/`dtm_view_create` NULL `err` contracts are inconsistent.
- Scene capacity doubling has no overflow/max; realloc failure silently drops draw commands and retains borrowed pointers.
- `dtm_pty_read` returns 0 without setting EOF when the master is already `-1`.
- `dtm_pty_resize` truncates dimensions to 16 bits and ignores ioctl errors.
- `dtm_utf8_decode`/terminal title truncation can split UTF-8.
- `tab_contains`, `pane_free_tree`, `collect_leaves`, `each_pane_in`, divider scans are recursive without depth limits.
- Closing a zoomed pane leaves `a->zoom` set; closing a background pane can steal focus; divider hit-testing ignores zoom/hidden nodes.
- Status bar is drawn after the palette, so a tall palette can be overpainted at the bottom.
- `dtm_keys_key_for_action` returns the first binding while dispatch uses the last match; palette hints can disagree with actual dispatch.
- Duplicate pane ids: split assigns the old leaf id to child `a` after `a` received a fresh id.
- Key repeat is discarded for every action, so resize/scroll does not auto-repeat.
- View custom names and session layout are not persisted; theme toggle is runtime-only and is undone by reload.
- `fb_wait` turns a negative timeout into a zero/negative `nanosleep`; only `POLLIN` is handled, so an unplugged evdev fd can make the main loop spin.
- fbdev scans 32 input nodes but stores only 16; keyboard detection is heuristic; no `EVIOCGRAB`.
- `DTM_INPUT_RESIZE` and `DtmInputEvent.width/height` are dead API.
- SDL drag/drop is not implemented; only internal pane drag is available.
- `dtm_backend_create` silently maps unknown backend names to SDL; the “unknown backend” error in `app_init` is unreachable.
- `show_view_names` default is false but the shipped config sets true; opacity/font defaults also differ from the shipped config. There is no schema/version or drift test.

---

## 4. Security and Robustness Assessment

No command injection was found in command handling: commands produce fixed action IDs; the shell is a trusted config value executed without a shell; `args_dispatcher` tokenizes in-process; theme/config paths are local-input trust boundaries.

Risks to track:

1. **Untrusted terminal output / PTY input:** parser bounds are mostly sane, but overlong UTF-8, signed OSC overflow, unbounded drain loops, and `CSI n S` can cause incorrect state, CPU spikes, or UI starvation.
2. **Untrusted PNG/file input:** unbounded decoded image allocation is a memory-exhaustion vector.
3. **Config persistence:** predictable temp file, symlink-following rename, no directory fsync and no concurrent-edit protection.
4. **Optional protocol code:** the confirmed older-KWin blur XML mismatch can kill the client on the fallback path.
5. **JSON numeric input:** unchecked double-to-int/float casts can invoke undefined behavior before clamps.
6. **Process lifecycle:** zombies and possibly orphaned process groups are a denial-of-service/cleanup issue.
7. **No sandbox/seccomp/landlock:** expected for a terminal, but should be stated in docs.

---

## 5. Performance Summary

Confirmed costs worth prioritizing:

- Eager scrollback: ~16 MiB per default pane, unbounded by pane/tab count; full-grid realloc/copy on resize.
- Full scene rebuild + present every 16 ms, plus 8 ms backend wait and VSync; idle CPU/battery burn.
- Font/theme reload on every config save, including two Fontconfig matches and recreation of 8192-slot caches.
- Glyph cache full-table scans/re-renders under CJK/emoji workloads; texture cache misses can allocate every frame.
- fbdev full-canvas clear + full blit + per-pixel scaling/blending; no wait-for-vsync/panning.
- Per-cell glyph commands and repeated `cmd_width` walks in UI drawing are acceptable for current sizes but scale poorly.

Not yet measured: actual frame times on X11/Wayland/NVIDIA/AMD, memory under 50+ tabs, and fbdev throughput. Pass 3 should measure before micro-optimizing.

---

## 6. Test Coverage Assessment

Present: terminal parser basics, SGR, alternate screen, margins, wide chars, wrap, scrollback, title, text range, key encoding; layout split/focus/move/close; keybinding parse/lookup; view registry/PNG smoke; command tree/completion/palette; font glyph smoke; config parse/reload; dark/light theme load/include.

Missing or weak:

- No `app.c` tests: focus actions, mouse/drag, palette state machine, config reload integration, view naming, tab scrolling, pane limits.
- No backend tests; much logic is `static` and untestable.
- No PTY spawn/read/write/backpressure/reap tests.
- No grid resize/scroll history matrices.
- No invalid/overlong/truncated UTF-8, OSC overflow, CSI stress tests.
- No wide-cell erase/insert/delete tests.
- No glyph/texture cache saturation or eviction tests.
- No config save/round-trip/atomic-failure/concurrent-edit tests.
- No theme cycle/include precedence/contrast regression tests.
- No fuzzing for VT, JSON config, theme include, or PNG metadata.
- No sanitizer/Valgrind/CI target.
- Existing tests are environment-coupled (live config values, host fonts, absolute PNG path), so they are not hermetic.

---

## 7. Pass 2 Starting Point (not approved, no implementation performed)

The following is the proposed agenda for the architecture pass, not a decided refactor.

### Candidate directory structure

```text
src/
  core/        grid.c vt.c terminal.c pty.c
  layout/      layout.c keys.c
  config/      config.c config_io.c theme.c
  render/      scene.c font.c
  views/       view.c view_terminal.c view_image.c
  commands/    commands.c palette.c
  app/         app.c input.c panes.c chrome.c palette_ui.c reload.c
  backends/    backend.c sdl/ fbdev/
tests/
  unit/ integration/ fixtures/
include/dtm/ stable public headers only
protocols/ generated Wayland protocol inputs
```

### Candidate interfaces and decisions

- Keep `DtmScene`, `DtmBackend`, and the provider vtable as architectural seams.
- Separate **persisted config** from **resolved runtime style**: a `DtmConfigStore` owns parsing/watching/saving; a resolved `DtmTheme`/`DtmUiStyle` owns final colors and precedence.
- Define explicit precedence for `colors.*` versus VSCode themes; the current “theme always wins” behavior is not documented.
- Add `DtmGaps{gap_x,gap_y}` (or a title inset) so layout, divider hit-testing, dragging, and cursor use one geometry source.
- Move terminal-only `fd/pump/flush/dead` out of the generic `DtmPaneView` contract (a terminal extension or provider subtype).
- Introduce a `DtmPaneManager` owning `PaneRt`/pane data transitions and eliminating duplicated back-pointers.
- Make all tree traversals dynamically sized or explicitly bounded with diagnostics; decide a hard maximum pane count and enforce it at split time.
- Add a PTY supervisor/reaper with explicit close/kill/wait semantics.
- Split `app.c` into `panes`, `input`, `chrome`, `palette_ui`, `reload`, and `dev_harness`.
- Keep the build hermetic: vendor/pin `args_dispatcher`, make fbdev independent of SDL where possible, add feature options and install rules.
- Add test fixtures and sanitizer/CI targets before wide refactoring.

### Suggested migration order (for approval later)

1. Add regression tests and sanitizer targets for the confirmed High issues.
2. Fix isolated correctness defects without moving modules: focus index, org blur XML, PTY reaping/input, resize anchoring, cache eviction.
3. Extract config store and resolved-style precedence.
4. Extract pane manager and remove fixed-capacity traversals.
5. Split app UI/input/palette and harden backends.
6. Measure and optimize scrollback/frame pacing only after correctness is locked.

---

## 8. Verification and Limitations (Pass 1)

- Source/tests/config were **not modified** during Pass 1.
- Existing CTest suite: **8/8 passed**.
- A temporary out-of-repo ASan/UBSan probe confirmed the signed OSC overflow and did not find a Critical default-path memory error in the terminal core.
- No full ASan/UBSan/TSan/Valgrind run, no fuzzing, no clang-tidy/cppcheck, and no performance measurements were performed during Pass 1.
- Findings marked “Potential” depend on external drivers/platform behavior and must be reproduced before being treated as confirmed.
- Post-fix verification is recorded in §9.

---

## 9. Pass 2/3 Execution Log (2026-12-01)

### Approved working decisions

- No big-bang rewrite: preserve `grid/vt/terminal/pty`, `DtmScene`, view and backend vtables; fix correctness and ownership first.
- Themes remain authoritative for terminal palette (the `colors.*` precedence question is left as explicit technical debt rather than silently changing theme behavior in this pass).
- Pane count is temporarily capped at 128 with a user-visible status message. This removes silent corruption/freezing; dynamic traversal and removal of the cap belong to the next architecture pass.
- UI persistence now covers tab-bar/status-bar/view-name visibility and the active dark/light theme.

### Implemented fixes

- `pane.focus_*`: corrected the action-index off-by-one; directional focus now works.
- Key repeat is allowed for focus, resize and scroll actions.
- Vertical pane resize now works in both directions; resize direction semantics are uniform for top/bottom/left/right.
- Divider hit-testing, dragging and cursor geometry now use separate `gap_x`/`gap_y`, matching the layout when view names add vertical title space.
- Terminal resize now keeps bottom rows/cursor and pushes removed top rows into scrollback; `main`/`alt` resize is transactional via `dtm_grid_resize_copy`.
- Live config reload now rebuilds from defaults instead of merging into the old config; removed fields/custom keybindings disappear correctly.
- `dtm_config_save_ui` persists visibility flags and `theme.active`; F6/theme commands now survive restart.
- SIGCHLD is ignored in the parent and reset in PTY children, fixing zombie accumulation without breaking child job control.
- `dtm_pty_write` returns accepted bytes and no longer reports silently dropped input as success.
- Font and SDL glyph caches are direct-mapped with bounded eviction; full caches no longer render blank glyphs or leak textures.
- Pane count is capped at 128 with a status message; traversal stacks were enlarged and guarded by the cap.
- UTF-8 overlong sequences are rejected; OSC code parsing is capped; `CSI 3J` clears the viewport offset; `CSI n S/T` work is bounded.
- Older-KWin blur protocol XML now matches upstream request order and uses a destructor `release`; double-destroy after release was removed.
- Added `-DDTM_SANITIZE=ON` CMake option (ASan+UBSan).
- Added regression tests for grid resize anchoring, vertical resize both ways, config reload replacement, config save/theme persistence, overlong UTF-8, OSC overflow and 3J.
- fbdev: modifier keysyms (`Control_L` etc.) are no longer serialized into the PTY as UTF-8 junk; Ctrl+D and other control chords work. Added Ctrl+D/modifier regression tests.
- fbdev/DRM input is now provided by the shared libinput subsystem (seat0, XKB, touchpad/touchscreen, tap, repeat); the earlier raw evdev scan and 25 fps ambient loop were replaced by event-driven rendering in the follow-up below.
- View title alignment: `window.view_name_align` supports `left|center|right`; also exposed as `view align ...` and three palette actions, and persisted by `dtm_config_save_ui`.
- Providers moved to `modules/terminal`, `modules/picture`, and new `modules/dummy`. `picture` supports an empty placeholder state; `image` remains an alias for old configs/CLI.
- Palette supports one-level nested drawers via `DtmPaletteItem.submenu` / `dtm_commands_submenu`. First drawer shows “View: Change to…”, second shows Terminal / Dummy / Picture / Picture File; Esc returns to the parent query.
- Active view can be replaced without recreating the tab/pane via `view change terminal|dummy|picture [path]` / palette “View: Change to …”. The old provider is destroyed only after the new one is created successfully; on failure the old view stays.

### Verification

- Normal build: pass; CTest **8/8**.
- ASan+UBSan build: build pass; CTest **8/8** with leak detection enabled after adding the fontconfig teardown.
- Leak-checked individual suites: all eight pass. `dtm_font_global_fini()` releases fontconfig global state, so `test_font` and a multi-tab app shutdown no longer report the one-time fontconfig/expat allocations.
- `build-asan/dtm` launched on Wayland with screenshot; no ASan/UBSan diagnostics.
- Manual verification: directional focus after split; theme toggle writes `theme.active`; KDE blur requested/enabled.
- Manual module verification: `view change dummy`, `view change picture`, and `view change terminal` replace only the active provider; alignment right renders at the right border edge. Palette exposes “View: Change to …” choices.
- `--list-displays` enumerates `/dev/dri/card*` connectors and modes; on this machine it shows eDP-1 1920×1080 and DP-1 up to 3840×2160. DRM auto-selects the connected connector with the largest preferred mode, and `preferred|max|WxH[@R]` modes are set natively without scaling. DRM master acquisition is correctly refused under a running Wayland session and is intended for a TTY.
- DRM/fbdev use libinput over evdev; the console is switched to `KD_GRAPHICS` while dtm owns the display. Devices are opened with `O_CLOEXEC`, so spawned shells cannot inherit input/DRM descriptors. No `EVIOCGRAB` is used, preserving VT-switch hotkeys; if no input device is available, backend init fails with an explicit `input` group/uaccess hint.
- Scrollback is now lazy: a terminal starts with the visible grid plus a small growth allowance; history grows only as output scrolls. Resize no longer allocates the full configured scrollback. This removes ~100 MB allocations/freezes per new 4K tab (and the apparent input disappearance during tab creation). Added lazy-history regression coverage.
- Historical file paths in the Pass 1 sections refer to pre-move locations. Providers now live under `modules/`; the application monolith was split under `src/app/`.
- `src/app.c` was decomposed into `app.c` (lifecycle/event loop, ~329 lines), `app_panes.c`, `app_ui.c`, `app_input.c`, `app_actions.c`, `app_editor.c`, `app_palette.c`, `app_runtime.c`, `app_demo.c`, with the private state/interface in `app_internal.h`.
- Backends moved to the top-level `backends/` directory: `backends/backend.c` registry, `backends/sdl/`, `backends/fbdev/`, `backends/drm/`. Selection is explicit (`fb`, `dri`, `sdl`, `x11`, `wayland`, `kmsdrm`) or `auto` (graphical environment → SDL, TTY+DRM → direct DRM, else fbdev).
- Added a direct DRM/KMS backend with connector selection, native preferred/max/exact modes, dumb buffers, page flipping, CRTC restore, evdev input, and `--list-displays`. Widescreen modes are rendered at the mode's native resolution; no 1920×1080→5120×1440 scale is applied.
- Display selection is available in `display.device`, `display.connector`, `display.mode`, `display.scale`, and CLI `--backend`, `--display`, `--device`, `--mode`, `--scale`, `--list-displays`.
- Launch parsing was replaced by `getopt_long`; `--image` and the `open_image` startup parameter were removed. Picture views are opened only explicitly via a view module command.
- DRM is an optional backend module (`DTM_HAVE_DRM`); if libdrm is absent the registry and `--list-displays` report that DRM is unavailable, while SDL/fbdev remain buildable.
- Backend catalog: `backends/sdl` (SDL3 X11/Wayland/KMSDRM), `backends/fbdev` (`/dev/fbN`), `backends/drm` (direct KMS/DRM connector + native mode). Auto mode selects SDL with a graphical environment, DRM on a TTY with accessible `/dev/dri`, otherwise fbdev.

### 9.1 Follow-up: typed actions, libinput bridge, rendering latency

- Input/action hot path is numeric end to end. `DtmMode` and `DtmActionId` replace mode/action strings; `DtmBinding` stores a parsed `DtmAction` plus backing text, and `dtm_keys_action()` fills a `DtmAction` by value. `app_action(App *, const DtmAction *)` dispatches with a switch. Strings survive only at the config/palette/command boundary (`app_action_text`, `dtm_keys_action` parsing is done once at config load).
- Fixed a critical DRM/fbdev input regression: libinput events were dispatched into `DtmLinuxInput`'s queue, but both backends' `poll_input` only drained their own empty `Fb.q`, so keyboard/mouse events never reached the application. `fb_poll_input()` now drains `dtm_linux_input_poll()` first and then backend-local events (quit/dump).
- Rendering no longer presents the full scene at a fixed 60 fps regardless of activity. The loop renders only on `dirty` or at a backend-provided ambient cadence: 12 fps for SDL and 6 fps for direct DRM/fbdev; with all idle animations disabled the clock refresh is 1 fps. Cursor easing marks the app dirty only while the interpolated cursor actually moves. This removed the constant idle full-scene rebuild and the associated input latency.
- SDL no longer requests a second vsync; the Wayland/X11 compositor already paces presentation. Blocking in `SDL_RenderPresent` on a missed refresh was adding avoidable latency.
- SDL rendering now uses a single shelf-packed glyph atlas and batched `SDL_RenderGeometry` quads for both glyphs and rectangles. Previously every glyph and every fill was an individual `SDL_RenderTexture`/`SDL_RenderFillRect` call, so a full 5K screen produced tens of thousands of draw calls per frame. The atlas keeps per-glyph UVs in the existing direct-mapped cache and is rebuilt on font changes or when full. Batches are flushed only at clip changes, images, or capacity boundaries, preserving scene order.
- libinput now repeats non-printable keys (arrows, Backspace, Delete, modified chords) as well as printable text; previous repeat state only tracked keys that produced UTF-8 text. If repeat events are already queued, `dtm_linux_input_wait()` returns without sleeping.
- Backends expose a minimum spacing between dirty frames: SDL presents immediately, while software DRM/fbdev coalesce to at most 30 fps. Ambient animation runs at the backend cadence (12 fps SDL, 6 fps DRM/fbdev) and drops to 1 fps when animations are off.
- Tab-title marquee no longer derives its offset from wall-clock time per frame. It uses a frame accumulator advanced by `dt` (30 px/s) with the offset quantized to whole pixels, a 1 s hold on first overflow, and a dedicated 30 fps refresh while moving. This removed 2–3 px jumps caused by redrawing at the ambient 12 fps with per-glyph pixel snapping.
- libinput vertical wheel sign corrected: positive now means "away from the user" (up), matching SDL and the app convention. Previously the negated value made the wheel appear dead at the scrollback bottom.
- Verified on X11 with synthetic pointer events: press/drag/release produce terminal text selection and wheel scrolls the view; app-level mouse routing (focus, divider drag, pane move) passes the existing `DTM_SELFTEST_MOUSE` harness. DWM gestures verified interactively: middle-click on a tab zooms (pixel-diff confirmed), middle-click on the status bar spawns a tab, `tab send 9` creates missing tags under ASan. Middle-click in a terminal pane pastes (st-style, bracketed-paste aware; uses the SDL clipboard, not X11 PRIMARY).
- DWM-style desktop management: new `tab.send:N` action moves the active pane to tab N (creating missing tabs, DWM-style tags); `tab send N` command and `shift+1..9` (tab mode) / `ctrl+alt+1..9` (normal) bindings added.
- Full DWM control model: super+drag moves a pane (alt kept as fallback; KWin grabs alt+drag, which is why pane moving appeared broken), super+Button3 resizes via the pane's divider, super+click on a tab sends the active pane there, middle-click on a tab zooms, middle-click on the status bar spawns a terminal. `bars.toggle` action + `bars` command toggle both bars.
- WM key-grab conflict solved with two key profiles: `keybindings` (windowed) and `tty_keybindings` (DWM super-set). `DtmBackend.own_input` (true for DRM/fbdev) selects the profile automatically, with `DTM_TTY_KEYS=1` as an override. Inside a real dwm the super grabs stay with the WM and dtm uses the non-super profile; on the TTY dtm owns the console and gets the full super-based control.
- eww-style browser controls: `DtmViewVtbl.command` slot with `back|forward|reload`, wired through `Runtime.evaluate` (`history.back()` etc.); commands `view back/forward/reload`, palette items, and `alt+shift+left/right/r` bindings.
- Browser input validated at protocol level: a standalone CDP client replaying the exact messages dtm sends (top-level `sessionId`, `Input.dispatchKeyEvent type=char`, `Input.dispatchMouseEvent mouseWheel`) typed "hello" into a page input field of headless chromium and read it back via `Runtime.evaluate` (PASS).
- New CEF pane provider (agreed: CEF primary, CDP fallback). `src/cef_browser.c` uses the pure C API over dlopen (no link-time or C++ dependency), vendoring CEF 156.0.32 capi/internal headers in `third_party/cef/`. Key learnings: `cef_api_hash(CEF_API_VERSION, 0)` must be called before any other CEF call; `base.size` must be the full struct size; the Spotify builds compile with all API guards on, so `CEF_API_VERSION=CEF_API_VERSION_999999` is required to match struct layouts; strings convert via `cef_string_utf8_to_utf16`/`cef_string_utf16_to_utf8` and are freed through their struct `dtor`; the client reference transfers to CEF at browser creation; object parameters in callbacks must be released. Offscreen OnPaint feeds `DTM_DRAW_IMAGE`; `view change cef`, `cef <url>`, toolbar (back/forward/reload, address bar) implemented in `modules/browser/view_cef.c`. Verified on this machine: init, page load, title propagation and input plumbing work end-to-end with the 156 distro (DTM_CEF_ROOT). WIP: streaming repaints after the initial OSR frame need the external BeginFrame driver (`external_begin_frame_enabled` + `send_external_begin_frame` after each paint) — current single-frame state is committed as the stable baseline.
- New `browser` pane provider (agreed approach: external browser, no own engine). `src/browser.c` spawns headless Chromium with `--remote-debugging-port=0`, connects to the DevTools browser WebSocket, attaches to the page target with `flatten:true`, streams live JPEG frames via `Page.startScreencast` (decoded with libjpeg into RGBA, drawn through `DTM_DRAW_IMAGE`), and forwards keys/mouse/wheel through `Input.dispatch*`. `sessionId` rides at the message top level for flattened sessions; frames are acked. The provider exposes `navigate` via a new `DtmViewVtbl.navigate` slot and the `view navigate <url>` command / palette item. Verified end-to-end on this machine: example.com renders in the pane (880×530 frame, page title propagated to the tab).
- DRM page-flip waiting is bounded to ~100 ms (20 × 5 ms) instead of up to 1 s, with a warning if the event never arrives. The next flip falls back to `drmModeSetCrtc` on failure.
- Fontconfig global state is released by `dtm_font_global_fini()` at shutdown; the previous persistent one-time fontconfig/expat allocations no longer appear as ASan leaks in the app or `test_font`.
- Measured with a temporary `DTM_PROFILE` hook and external `/proc/<pid>/stat` sampling: a 1200×760 hidden X11 window went from ~47 fps and ~40% CPU in idle (continuous presentation) to ~11 fps with zero dirty frames and substantially lower CPU. At 3840×1080, idle dropped to ~7% of one core; continuous shell output used ~15% CPU; a full-screen 25k-glyph redraw loop used ~11% CPU on the OpenGL/X11 path. The profiling hook was removed after measurement.
- Verification after the follow-up: normal CTest 8/8; ASan+UBSan CTest 8/8; multi-tab demo under ASan exits without diagnostics or leaks.

### Remaining technical debt (next passes)

- Split `app.c` into pane management, input, chrome, palette UI, reload and dev harness.
- The 128-pane cap is removed: traversal stacks, the PTY poll array and dead-view list are sized dynamically from the actual pane count; a 150-split stress selftest runs under ASan (151 panes, no diagnostics).
- Introduce explicit persisted-config vs resolved-runtime-style separation and decide `colors.*` precedence.
- Lazy scrollback is implemented; full damage-rectangle rendering is still future work. Rendering is now event-driven, but a dirty frame still rebuilds and redraws the whole scene.
- Full fbdev validation (mapping size, channel offsets, 24 bpp, poll errors) and X11 blur support. Input is shared through libinput, but DRM/fbdev still duplicate the software renderer; extract a shared software canvas/render core next.
- Broader terminal protocol matrix, mouse motion forwarding, wide-cell erase, per-screen saved cursor.
- Hermetic fixtures, PTY/backend tests, fuzzing of VT/JSON/PNG, and CI with sanitizers.

---

## Appendix — Original audit brief

# Senior/Staff C Engineer — Full Codebase Audit & Refactoring

Act as a Senior/Staff-level C Systems Software Engineer, Software Architect, and Security Auditor.

Your task is to perform a comprehensive review of the entire codebase, identify existing and potential defects, evaluate architectural decisions, and improve the project where justified.

Do not limit yourself to superficial code style or formatting. Approach this as a production-grade systems software review.

## 1. Initial Codebase Analysis

Before modifying anything:

- Inspect the entire repository structure.
- Read all source files, headers, build scripts, configuration files, tests, and documentation.
- Identify the project's purpose, responsibilities, execution flow, and main components.
- Identify external dependencies and their usage.
- Understand the current architecture and module relationships.
- Identify public APIs, internal APIs, data structures, and ownership boundaries.
- Understand the build system and supported platforms.

Create an architectural overview describing:
- Main modules and their responsibilities.
- Dependencies between modules.
- Data flow and control flow.
- Public interfaces and internal implementation details.
- Potential architectural bottlenecks.

Do not assume that the existing architecture is correct.

## 2. Critical C Code Audit

Review every source file and header for potential defects.

### Memory management
- Memory leaks.
- Use-after-free.
- Double-free.
- Buffer overflows and underflows.
- Out-of-bounds access.
- Uninitialized memory.
- Invalid pointer arithmetic.
- Incorrect allocation sizes.
- Integer overflow in allocation calculations.
- Incorrect ownership and lifetime management.
- Missing cleanup paths.
- Incorrect realloc() handling.
- Stack overflows and excessive stack usage.

### Undefined and implementation-defined behavior
- Strict aliasing violations.
- Alignment issues.
- Signed integer overflow.
- Invalid shifts.
- Unsequenced modifications.
- Invalid pointer conversions.
- Incorrect format specifiers.
- Misuse of variadic functions.
- Unaligned memory access.
- Reliance on compiler-specific behavior without justification.

### Concurrency and synchronization
If the project uses threads or asynchronous execution, inspect:

- Data races.
- Deadlocks.
- Race conditions.
- Incorrect mutex usage.
- Missing synchronization.
- Atomic memory ordering.
- False sharing.
- Thread lifecycle management.
- Resource cleanup during shutdown.
- Reentrancy and thread safety.

### Error handling
- Missing return-value checks.
- Incorrect errno handling.
- Lost error information.
- Inconsistent error propagation.
- Silent failures.
- Incorrect handling of partial reads/writes.
- Resource leaks on error paths.
- Incorrect assumptions about system calls.

### API and ABI
- Incorrect function contracts.
- Inconsistent header declarations.
- Missing const correctness.
- Incorrect type usage.
- Unnecessary public symbols.
- API inconsistencies.
- ABI compatibility problems.
- Unclear ownership contracts.

## 3. Architecture Review

Evaluate whether the project has a clean and maintainable architecture.

Pay particular attention to:

- Separation of concerns.
- Single Responsibility Principle.
- High coupling between modules.
- Unnecessary dependencies.
- Circular dependencies.
- Poor abstractions.
- Duplicated logic.
- God functions and oversized source files.
- Global mutable state.
- Unclear module boundaries.
- Inconsistent interfaces.
- Poor encapsulation.
- Unnecessary complexity.

Determine whether the project should be divided into independent modules.

If appropriate, propose a modular architecture with:

- Clearly defined module responsibilities.
- Minimal public interfaces.
- Private implementation details.
- Explicit dependencies.
- Well-defined ownership of resources.
- Predictable initialization and shutdown.
- Centralized error handling where appropriate.

Avoid overengineering. Do not introduce abstractions, frameworks, or design patterns without a concrete benefit.

## 4. Performance Review

Identify potential performance problems:

- Unnecessary memory allocations.
- Excessive copying.
- Inefficient algorithms.
- Unnecessary system calls.
- Poor cache locality.
- Excessive branching.
- Unnecessary synchronization.
- Inefficient data structures.
- Poor memory layout.
- Unnecessary string operations.
- Inefficient I/O.

For systems-level code, consider:
- CPU cache behavior.
- Memory alignment.
- NUMA considerations where relevant.
- SIMD opportunities where justified.
- Syscall overhead.
- Lock contention.
- Memory bandwidth.

Do not optimize based on assumptions. Distinguish measurable performance issues from theoretical opportunities.

## 5. Security Review

Inspect for:

- Integer overflow vulnerabilities.
- Buffer handling vulnerabilities.
- Format string vulnerabilities.
- Command injection.
- Path traversal.
- Incorrect permissions.
- Unsafe temporary file handling.
- TOCTOU vulnerabilities.
- Improper input validation.
- Untrusted data handling.
- Resource exhaustion and denial-of-service conditions.
- Incorrect cryptographic API usage, if applicable.

Consider realistic attack scenarios and their impact.

## 6. Build System and Portability

Review:

- Makefile/CMake/build scripts.
- Compiler flags.
- Warning configuration.
- Dependency management.
- Feature detection.
- Platform-specific code.
- POSIX compliance.
- Linux-specific assumptions.
- Compiler portability.
- Debug and release configurations.

Ensure the project can be built reproducibly.

Do not silently remove compiler warnings or disable diagnostics to make the build pass.

## 7. Testing and Diagnostics

Evaluate the existing test coverage.

Identify missing tests for:
- Boundary conditions.
- Invalid inputs.
- Error paths.
- Resource cleanup.
- Concurrent execution.
- Memory management.
- Regression scenarios.

Where appropriate, use:
- AddressSanitizer (ASan).
- UndefinedBehaviorSanitizer (UBSan).
- ThreadSanitizer (TSan).
- Valgrind.
- GCC and Clang warnings.
- Static analysis tools such as clang-tidy and Cppcheck.
- Fuzzing for parsers and input-processing code.

Do not claim that a test passed unless you actually executed it.

## 8. Refactoring

After completing the audit, propose and implement justified improvements.

Priorities:

1. Fix correctness bugs.
2. Fix memory safety issues.
3. Fix undefined behavior.
4. Fix concurrency problems.
5. Improve error handling.
6. Improve module boundaries.
7. Reduce unnecessary coupling.
8. Simplify complex code.
9. Improve naming and readability.
10. Optimize performance where justified.

Refactoring requirements:

- Preserve existing functionality.
- Preserve public API and ABI unless a change is explicitly justified.
- Avoid unnecessary breaking changes.
- Keep the implementation idiomatic C.
- Prefer simple and explicit interfaces.
- Avoid unnecessary dynamic allocation.
- Avoid unnecessary global state.
- Make resource ownership explicit.
- Keep functions focused and reasonably sized.
- Keep headers minimal.
- Do not expose internal implementation details.
- Avoid excessive abstraction.

Do not rewrite working code merely to make it look different.

## 9. Documentation

Update documentation where necessary.

Document:
- Module responsibilities.
- Public interfaces.
- Ownership and lifetime rules.
- Error handling contracts.
- Initialization and shutdown requirements.
- Non-obvious architectural decisions.

Use comments to explain WHY something is done, not simply WHAT the code does.

## 10. Execution Strategy

Work incrementally.

Phase 1: Repository reconnaissance and architecture mapping.

Phase 2: Full static code review and defect identification.

Phase 3: Prioritized audit report.

Phase 4: Refactoring proposal and target architecture.

Phase 5: Implement fixes in small, logically separated changes.

Phase 6: Build and test after each meaningful change.

Phase 7: Final review of the modified codebase.

Important rules:

- Do not blindly modify files before understanding their responsibilities.
- Do not make massive, unrelated changes in a single pass.
- Do not silently change application behavior.
- Do not suppress warnings instead of fixing their causes.
- Do not invent requirements that are not present in the project.
- If a design decision is ambiguous, explain the alternatives.
- If a change could break compatibility, explain the consequences first.
- If a problem cannot be verified, label it as a potential issue rather than a confirmed bug.
- Keep track of all modified files and explain why they were changed.

## 11. Final Deliverables

Produce a final report containing:

### A. Architecture Overview
Current architecture, module responsibilities, dependencies, and identified architectural weaknesses.

### B. Critical Findings
A list of discovered problems with:
- Severity: Critical / High / Medium / Low.
- File and line number.
- Problem description.
- Why it is a problem.
- Potential consequences.
- Recommended solution.

### C. Architecture Improvements
Proposed and implemented modular architecture, module interfaces, and dependency relationships.

### D. Refactoring Summary
Files changed, changes made, and reasoning behind each significant modification.

### E. Testing Results
Build results, tests executed, sanitizers used, and any remaining failures.

### F. Remaining Technical Debt
Known limitations, unresolved issues, and recommendations for future improvements.

### G. Final Assessment
Evaluate the codebase in terms of:
- Correctness.
- Memory safety.
- Security.
- Maintainability.
- Modularity.
- Performance.
- Portability.
- Production readiness.

Be rigorous, technically precise, and critical. Prioritize correctness and maintainability over stylistic preferences.
