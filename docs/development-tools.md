# Development tools

Run these commands from the repository root inside the native development shell:

```bash
nix develop ./nix
```

## Tests and code checks

| Command | Purpose |
| --- | --- |
| `make test` | Build the native debug configuration and run unit tests |
| `make test-verbose` | Run tests from the existing debug build with verbose output |
| `make format-check` | Check C/C++ formatting without editing files |
| `make format` | Apply clang-format to C/C++ sources |
| `make check` | Build the native debug configuration and run clang-tidy |
| `make test-sanitizers` | Build and run native tests with AddressSanitizer and UBSan |

Tests live in [tests/](../tests/), with their source list in [tests/meson.build](../tests/meson.build). Formatting settings are in [.clang-format](../.clang-format), static analysis rules are in [.clang-tidy](../.clang-tidy), and the clang-tidy invocation is defined in [scripts/solution-controller.sh](../scripts/solution-controller.sh). Review the diff after applying formatting.

The sanitizer target uses a separate build directory, `build/builddir-sanitize-address-undefined`, so it does not replace the regular debug build.

## VS Code

[.vscode/tasks.json](../.vscode/tasks.json) defines **Project Build Tasks**, which prompts for an operation, architecture, and build type. It also provides direct build and application launch tasks, plus a **Launch Emscripten Server** task.

The **Debug Application (Meson)** configuration in [.vscode/launch.json](../.vscode/launch.json) starts GDB after the native debug build. It uses the `cppdbg` adapter, so the Microsoft C/C++ extension and GDB must be available to the editor.

Build scripts update the root `compile_commands.json` link to the most recent build. If code navigation shows flags for the wrong target, rebuild the target you are working on.

## Devcontainer and Codespaces

The configuration in [.devcontainer/devcontainer.json](../.devcontainer/devcontainer.json) supplies an Ubuntu environment with Nix and forwards port `6931` for the WASM server. Its setup script prepares flakes and prefetches the native shell. Use the same commands from the [Quick start](../README.md#quick-start) in the container terminal.

## Build options and API documentation

[meson_options.txt](../meson_options.txt) defines `build_tests` and `wasm_opt_level`. For example, after configuring a WASM debug build, explicitly disable optimization with:

```bash
nix develop ./nix#wasm
meson configure build/builddir-wasm-debug -Dwasm_opt_level=O0
make build-wasm-debug
```

Leave the WASM shell with `exit` when finished. To regenerate the API reference, run `make doxygen` in the native Nix shell. The generated entry point is `docs/html/index.html`. The API reference describes the C++ interfaces; the guides in this directory describe how to build, debug, and adapt the project.

## CI workflows and troubleshooting

The repository runs six GitHub Actions workflows under `.github/workflows/` (`quality.yml`, `native.yml`, `static-analysis.yml`, `sanitizers.yml`, `cross-builds.yml`, and `docs.yml`). Common failure modes and fixes:

### Formatting (`quality.yml`)
- `make format-check` runs `clang-format` with `--Werror` against [.clang-format](../.clang-format).
- Any unformatted C/C++ change fails the **Quality** workflow. Run `make format` inside `nix develop ./nix` before committing and inspect the diff.

### Linux ARM64 cross-builds (`cross-builds.yml`)
- `src/app/Application.cpp` enables Linux adapters (`UmbrielAdapter`, `EvdevShadowCapture`, `WtypeTextInjector`) under `#if defined(__linux__)`.
- In [meson.build](../meson.build), those sources must be gated on `is_linux` (`host_machine.system() == 'linux' and not is_wasm`), **not** `is_native`. Using `is_native` omits the adapter object files on `aarch64-unknown-linux-gnu` cross-builds and causes undefined reference linker errors (while Windows and Emscripten/WASM still exclude them).

### GitHub Pages deployment (`docs.yml`)
- `actions/configure-pages@v5` fails with HTTP 404 (`Get Pages site failed`) if GitHub Pages has not been enabled for the repository yet.
- Keeping `enablement: true` under `Configure GitHub Pages` in [.github/workflows/docs.yml](../.github/workflows/docs.yml) allows the workflow to enable Pages automatically using its `pages: write` and `id-token: write` permissions.

### Magic Nix Cache throttling
- Transient `HTTP error 418` / `ResourceExhausted` log lines from `magic-nix-cache` mean GitHub Actions Cache rate-limited the cache proxy during that run. Nix automatically falls back to `cache.nixos.org`, so these lines alone are not the root cause of a build failure.
