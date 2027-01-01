# AutoLayout

[![Quality](https://github.com/tomasmark79/auto-layout/actions/workflows/quality.yml/badge.svg?branch=main)](https://github.com/tomasmark79/auto-layout/actions/workflows/quality.yml)
[![Native](https://github.com/tomasmark79/auto-layout/actions/workflows/native.yml/badge.svg?branch=main)](https://github.com/tomasmark79/auto-layout/actions/workflows/native.yml)
[![Static analysis](https://github.com/tomasmark79/auto-layout/actions/workflows/static-analysis.yml/badge.svg?branch=main)](https://github.com/tomasmark79/auto-layout/actions/workflows/static-analysis.yml)
[![Sanitizers](https://github.com/tomasmark79/auto-layout/actions/workflows/sanitizers.yml/badge.svg?branch=main)](https://github.com/tomasmark79/auto-layout/actions/workflows/sanitizers.yml)
[![Cross builds](https://github.com/tomasmark79/auto-layout/actions/workflows/cross-builds.yml/badge.svg?branch=main)](https://github.com/tomasmark79/auto-layout/actions/workflows/cross-builds.yml)
[![Documentation](https://github.com/tomasmark79/auto-layout/actions/workflows/docs.yml/badge.svg?branch=main)](https://github.com/tomasmark79/auto-layout/actions/workflows/docs.yml)

<p align="center">
  <img src="assets/AutoLayoutLogo.svg" alt="AutoLayout logo" width="36%">
</p>

Offline-first **C++20** daemon/CLI for automatic **EN ↔ CZ** keyboard layout switching, Czech diacritics restoration, and physical-keymap reverse correction.

Currently implemented and actively tested on **Linux / NixOS** with **Noctalia / Umbriel (Wayland)** and **Windows** (with a per-user NSIS installer bundling the offline dictionaries). Both platforms currently use the custom QWERTY [`czenglish`](assets/layouts/czenglish.json) (`cze`) layout; on Windows, layout switching targets the **first Czech keyboard in order**. All decision logic lives in an OS-independent core library (`AutoLayoutLib`), ready to be wired into other Linux compositors and standard Czech layouts (`cz` QWERTZ / `cz(qwerty)`).

---

## Core Principles & Privacy

- **Strictly offline by default:** Zero network calls, zero telemetry, zero cloud dependencies. External prediction providers are disabled at build time (`-Denable_external_provider=false` in [meson_options.txt](meson_options.txt)).
- **Fast local dictionaries:** ~5.16M word forms expanded from Nixpkgs Hunspell (`cs_CZ` + `en_US`) via [scripts/build-dicts.py](scripts/build-dicts.py) and queried through zero-copy `mmap` binary search in a few milliseconds with minimal RAM overhead.
- **Guard / Context Gate:** Automatically bypasses terminals (`kitty`, `alacritty`, `foot`, `wezterm`, `ghostty`), password managers (`KeePassXC`, `bitwarden`, `1password`), URLs, file paths, CLI flags, `snake_case`, `camelCase`, versions, hex literals, and ambiguous short tokens (`ok`, `no`, `cd`, `ls`, `a`, `i`, `k`, `o`, `s`, `u`, `v`, `z`, …).
- **Safe reverse correction order:** Never switches layout mid-word. Evaluates on natural boundaries (whitespace and sentence punctuation `. , ! ?`, preserving technical dots and `czenglish` `;` inside words), rewrites the token first, aborts cleanly on concurrent input races, and switches layout only afterwards.
- **Single-step Undo & Kill-switch:** Every applied edit arms a single-slot `UndoWindow` (`Alt+Backspace` restores the original token + previous layout and suppresses immediate re-editing). A global kill-switch (`Ctrl+Alt+P`) pauses/resumes immediately and flushes the buffer.
- **Title-churn safe:** Tracks window identity (`app_id` + `window_id` + `purpose`), so apps that update their window title on every keystroke (e.g. Sticky Notes) do not clear the typing buffer.
- **Separate language & layout state:** Distinguishes *which language you are typing* (`cz` / `en`) from *which keyboard layout is active* (`us` / `cze`), with a 3-word context window for smooth code-switching (`"Používám Wayland a NixOS"` stays intact; `"this is working"` switches cleanly to `us`).

---

## Architecture & Portability

The core decision pipeline (`Protocol/` + `Core/`) has **no OS, Wayland, or network dependencies**. Platform integration sits behind five thin virtual adapter interfaces under [include/AutoLayoutLib/Adapters/](include/AutoLayoutLib/Adapters/):

- `IInputCapture` — keystroke / cursor / paste stream (currently [EvdevShadowCapture](include/AutoLayoutLib/Adapters/EvdevShadowCapture.hpp), read-only without `EVIOCGRAB`)
- `IContextProvider` — active window & content purpose (currently [UmbrielAdapter](include/AutoLayoutLib/Adapters/UmbrielAdapter.hpp) via `umbriel subscribe keyboard_layout,windows`)
- `ITextInjector` — token replacement (currently [WtypeTextInjector](include/AutoLayoutLib/Adapters/WtypeTextInjector.hpp) via `fork`/`execvp` with generation check)
- `ILayoutBackend` — read/switch active keyboard layout (currently [UmbrielAdapter](include/AutoLayoutLib/Adapters/UmbrielAdapter.hpp) via `umbriel msg keyboard-layout-next`)
- `IStatusSink` — indicator state and decision event output (structured logs / JSON lines)

| Location | Purpose |
| --- | --- |
| [include/AutoLayoutLib/Protocol/](include/AutoLayoutLib/Protocol/) | Versioned JSON contracts (`FocusContext`, `KeyStrokeEvent`, `DecisionEvent`, `ControlCommand`, `DaemonIndicatorState`, `LayoutProfile`) |
| [include/AutoLayoutLib/Core/](include/AutoLayoutLib/Core/) | OS-independent domain: `Guard` + `EgressSanitizer`, `LayoutMap`, `Buffer`, `Estimator`, `Corrector`, `Fsm`, `IPredictorProvider` |
| [include/AutoLayoutLib/Adapters/](include/AutoLayoutLib/Adapters/) | Platform adapter interfaces and Linux/Umbriel implementations |
| [src/app/Application.cpp](src/app/Application.cpp) | CLI entrypoint (`--shadow-repl`, `--replay`, `--shadow-umbriel`, `--auto-umbriel`, `--check-config`, `--status`) |
| [assets/](assets/) | Default offline config ([config.default.json](assets/config.default.json)), [`czenglish.json`](assets/layouts/czenglish.json), and curated [CZ/EN seed lexicon](assets/lang/cz_en_lexicon.json) |
| [scripts/](scripts/) | Dictionary builder ([build-dicts.py](scripts/build-dicts.py)), corpus benchmark ([corpus-benchmark.py](scripts/corpus-benchmark.py)), and build helpers |
| [tests/](tests/) | GoogleTest suite (20 test targets including `CorpusBenchmarkTest`) and literary test corpora |
| [nix/flake.nix](nix/flake.nix) | Reproducible Nix dev shells, Hunspell dictionary derivation, and wrapped `auto-layout` package |

---

## Quick Start

Requires **Git** and **Nix with flakes enabled**.

```bash
git clone https://github.com/tomasmark79/auto-layout.git
cd auto-layout
nix develop ./nix

# Build debug binary (automatically links generated Hunspell dicts into build/builddir-debug/assets/dicts)
make debug

# Run all 20 GoogleTest suites (including full-dictionary and literary corpus benchmarks)
make test

# Run the same suite with AddressSanitizer + UBSan
make test-sanitizers

# Build the standalone wrapped Nix package (bundles offline dictionaries)
nix build ./nix#auto-layout
```

### CLI Modes

```bash
# Interactive offline Shadow REPL (read-only, no text is modified)
./build/builddir-debug/auto-layout --shadow-repl

# Batch replay from stdin or file as JSON (simulate starting on us or cze)
printf 'Jsem 6lut7 kon94ek.\n' \
  | ./build/builddir-debug/auto-layout --replay - --replay-layout us

# Live read-only Shadow Mode attached to Umbriel/Wayland
./build/builddir-debug/auto-layout --shadow-umbriel

# Live Auto Mode on Umbriel/Wayland (fixes physical layout mismatches like d2kuji -> děkuji
# and switches layout by default; does not add diacritics to plain ASCII)
./build/builddir-debug/auto-layout --auto-umbriel

# Layout switching only (disable all text rewriting)
./build/builddir-debug/auto-layout --auto-umbriel --layout-only

# Full text rewriting (physical mismatches + plain ASCII Czech diacritics)
./build/builddir-debug/auto-layout --auto-umbriel --enable-text-edits

# Rewrite mismatches only, without switching layout
./build/builddir-debug/auto-layout --auto-umbriel --no-switch

# Build the Windows NSIS installer (bundles auto-layout.exe + assets + offline dicts)
nix develop ./nix#windows --command make package-windows-installer
# Output: build/AutoLayout-0.0.1-Setup.exe

# Validate default offline configuration and inspect indicator state
./build/builddir-debug/auto-layout --check-config
./build/builddir-debug/auto-layout --status
```

### Windows Modes & Installer

The Windows installer (`AutoLayout-*-Setup.exe`, built with NSIS) is automatically published to [GitHub Releases](https://github.com/tomasmark79/auto-layout/releases/latest) on every build of `main`. It installs per-user into `%LOCALAPPDATA%\AutoLayout` (no admin rights required) with optional login autostart and a system tray icon. It uses the `czenglish` mapping and targets the **first Czech keyboard layout in order**.

```powershell
# Auto Mode hidden in the system tray (default Start Menu / autostart shortcut)
auto-layout.exe --auto-windows --tray

# Live read-only Shadow Mode in console
auto-layout.exe --shadow-windows
```

### Runtime Shortcuts (`--auto-umbriel`)

| Shortcut | Action |
| --- | --- |
| `Alt+Backspace` | Single-step Undo (restores last token + previous layout and prevents immediate re-edit) |
| `Ctrl+Alt+P` | Global kill-switch (immediate Pause / Resume, flushes buffer) |
| `Ctrl+C` | Clean shutdown |

### NixOS / Home Manager `systemd --user` Integration (Umbriel)

The Nix package wraps the binary with `AUTO_LAYOUT_DICT_DIR` so it runs cleanly without extra environment variables:

```nix
systemd.user.services.auto-layout = {
  Unit = {
    Description = "AutoLayout switcher and Czech diacritics restorer (Umbriel)";
    PartOf = [ "umbriel-session.target" ];
    BindsTo = [ "umbriel-session.target" ];
    After = [ "umbriel-session.target" ];
  };
  Service = {
    Environment = [
      "PATH=${lib.makeBinPath [ pkgs.nixon.umbriel pkgs.wtype pkgs.coreutils ]}"
    ];
    ExecStart = "${pkgs.nixon.auto-layout}/bin/auto-layout --auto-umbriel";
    Restart = "on-failure";
    RestartSec = 2;
  };
  Install = {
    WantedBy = [ "umbriel-session.target" ];
  };
};
```

Inspect live decisions and debug logs with:

```bash
systemctl --user status auto-layout.service
journalctl --user -u auto-layout.service -f
```

---

## Corpus Benchmark Results

Measured with [scripts/corpus-benchmark.py](scripts/corpus-benchmark.py) against real literary prose stored under `tests/corpora/`:

- **EN:** Arthur Conan Doyle — *A Scandal in Bohemia* (Project Gutenberg #1661, ~3,331 tokens)
- **CZ:** Jan Neruda — *Povídky malostranské / Figurky* (Czech Wikisource, ~3,288 tokens)

| Scenario | Tokens | Result |
| --- | ---: | --- |
| **A:** EN story on `us` | 3,331 | `false_edits`: **0 (0.000 %)**, `false_switches`: **1 (0.030 %)** |
| **B:** CZ story on `cze` | 3,288 | `false_switches`: **0 (0.000 %)**, `false_edits`: **3 (0.091 %)** *(archaic forms)* |
| **C:** CZ without diacritics on `us` | 3,288 | **943 / 963 (97.92 % precision)** |
| **D:** CZ typed via `czenglish` keys on `us` | 3,288 | **1,379 / 1,392 (99.07 % precision)** |

Re-run locally at any time:

```bash
nix develop ./nix --command python3 scripts/corpus-benchmark.py
```

All **20/20** GoogleTest suites pass under both Debug and `ASan + UBSan` (`CorpusBenchmarkTest` processes both stories in ~0.24 s).

---

## Roadmap

### Completed
- **Phase 0 — Contracts & Core Skeleton:** JSON protocol contracts, `ContextGuard` + `EgressSanitizer`, `LayoutMap` (`czenglish`), `LineBuffer`, `CoreFsm`, kill-switch states, adapter interfaces, and offline-only build option.
- **Phase 1 — Shadow Mode:** Zero-copy `mmap` CZ/EN Hunspell dictionaries (~5.16M entries), homograph protection (`cz_ambiguous_ascii.txt`), `LanguageLayoutEstimator`, interactive `--shadow-repl`, `--replay`, and read-only `--shadow-umbriel`.
- **Phase 2 — Reverse Correction & Umbriel Service:** `ReverseCorrector`, `WtypeTextInjector`, live `--auto-umbriel` (+ `--no-switch`), immediate evaluation on sentence punctuation (`. , ! ?`), 3-word `cze → us` context window, title-change guard, literary corpus benchmarks, and wrapped NixOS `systemd --user` service.

### Planned
- **Standard Czech keyboard profiles:** Add standard `cz` (QWERTZ) and `cz(qwerty)` layout profiles alongside `czenglish`.
- **Additional Linux adapters:** Support IBus/GNOME and other Wayland compositors (Hyprland, Niri, Sway) using the same `Core` library.
- **Windows port:** Implement Windows adapters (`IInputCapture`, `IContextProvider`, `ITextInjector`, `ILayoutBackend`) building on the project's existing cross-compilation foundation, once daily-driver tuning on NixOS is complete.
- **Phase 3 — Ghost-Text Next-Word Prediction:** Optional offline-first cascade behind `IPredictorProvider` with mandatory `EgressSanitizer` gating for any future opt-in external provider.

---

## Template & Further Guides

This repository was bootstrapped from the **NixonCpp** C++20/Meson/Nix template. The original template README is preserved intact for reference:

- [Original template README (NixonCpp)](docs/template-readme.md)
- [Build targets and packaging](docs/build-targets.md) — native Linux, ARM64, Windows, and WebAssembly cross-builds.
- [Debugging](docs/debugging.md) — native debugging with GDB and browser debugging with C++ source maps.
- [Development tools](docs/development-tools.md) — tests, formatting, static analysis, sanitizers, CI workflows and troubleshooting, and editor integration.

## Support

If AutoLayout helps with your workflow, you can support its development:

[![PayPal](https://img.shields.io/badge/PayPal-Donate-blue?logo=paypal)](https://paypal.me/TomasMark)

## Authorship and AI assistance

Designed and guided by Tomáš Mark for daily use on NixOS / Noctalia / Umbriel. AI was used as an implementation and testing assistant; architecture, UX principles, verification, and responsibility for the result remain with the author.

## License

[MIT](LICENSE)
