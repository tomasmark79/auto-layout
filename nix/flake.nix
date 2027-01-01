{
  description = "Project development shells (flake wrapper)";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";

    # Current WASM toolchain; exact revision is recorded in flake.lock.
    nixpkgs-wasm.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs =
    {
      self,
      nixpkgs,
      nixpkgs-wasm,
      flake-utils,
    }:
    flake-utils.lib.eachSystem [ "x86_64-linux" "aarch64-linux" ] (
      system:
      let
        pkgs = import nixpkgs { inherit system; };
        pkgsWasm = import nixpkgs-wasm { inherit system; };
        pkgsAarch64 = pkgs.pkgsCross.aarch64-multiplatform;

        autoLayoutDicts =
          pkgs.runCommand "auto-layout-dicts"
            {
              nativeBuildInputs = with pkgs; [
                hunspell
                python3
              ];
            }
            ''
              mkdir -p "$out/share/auto-layout/dicts"
              python3 ${../scripts/build-dicts.py} \
                --cs-dic ${pkgs.hunspellDicts.cs_CZ}/share/hunspell/cs_CZ.dic \
                --cs-aff ${pkgs.hunspellDicts.cs_CZ}/share/hunspell/cs_CZ.aff \
                --en-dic ${pkgs.hunspellDicts.en_US}/share/hunspell/en_US.dic \
                --en-aff ${pkgs.hunspellDicts.en_US}/share/hunspell/en_US.aff \
                --unmunch ${pkgs.hunspell}/bin/unmunch \
                --out-dir "$out/share/auto-layout/dicts"
            '';

        projectPackage = pkgs.stdenv.mkDerivation {
          pname = "auto-layout";
          version = pkgs.lib.strings.trim (builtins.readFile ../VERSION);

          src = pkgs.lib.cleanSource ../.;

          nativeBuildInputs = with pkgs; [
            meson
            ninja
            pkg-config
            makeWrapper
          ];

          buildInputs = with pkgs; [
            fmt
            nlohmann_json
            cxxopts
          ];

          mesonFlags = [
            "-Dbuild_tests=disabled"
          ];

          postInstall = ''
            mkdir -p "$out/share/auto-layout"
            cp -r ${autoLayoutDicts}/share/auto-layout/dicts "$out/share/auto-layout/"
            wrapProgram "$out/bin/auto-layout" \
              --set-default AUTO_LAYOUT_DICT_DIR "$out/share/auto-layout/dicts"
          '';

          meta = with pkgs.lib; {
            description = "AutoLayout – offline auto-layout switcher and Czech diacritics restorer";
            license = licenses.mit;
            maintainers = [ maintainers.tomasmark79 ];
            platforms = platforms.linux;
          };
        };
      in
      {
        # ── Nix package ──────────────────────────────────────────────────────
        packages.auto-layout = projectPackage;
        packages.default = projectPackage;

        # ── Runnable app ─────────────────────────────────────────────────────
        apps.auto-layout = {
          type = "app";
          program = "${projectPackage}/bin/auto-layout";
        };
        apps.default = self.apps.${system}.auto-layout;

        # ── Dev shells ───────────────────────────────────────────────────────
        devShells.default = pkgs.mkShell {
          name = "project-dev";

          buildInputs = with pkgs; [
            meson
            cmake
            ninja
            pkg-config

            gcc
            gdb
            clang-tools
            clang

            doxygen
            graphviz

            fmt
            nlohmann_json
            cxxopts

            gtest
            ccache

            hunspell
            hunspellDicts.cs_CZ
            hunspellDicts.en_US
            python3
            autoLayoutDicts
          ];

          shellHook = ''
            export AUTO_LAYOUT_DICT_DIR="${autoLayoutDicts}/share/auto-layout/dicts"
            # Export lib dirs so bundle-deps.sh can locate runtime .so files.
            export BUNDLE_LIB_DIRS=""
            for pkg in ${pkgs.fmt}; do
              [ -d "$pkg/lib" ] && BUNDLE_LIB_DIRS="$BUNDLE_LIB_DIRS:$pkg/lib"
            done
            export BUNDLE_LIB_DIRS="''${BUNDLE_LIB_DIRS#:}"

            echo "🚀 Project Development Environment"
            echo "   Meson version: $(meson --version)"
            echo "   GCC version: $(gcc --version | head -n1)"
            echo ""
            echo "Quick commands:"
            echo "   make build           - Build the project (release)"
            echo "   make debug           - Build in debug mode"
            echo "   make test            - Run tests"
            echo ""
            echo "Cross-compilation:"
            echo "   make cross-aarch64   - Build for ARM64"
            echo "   make cross-windows   - Build for Windows"
            echo "   make cross-wasm      - Build for WebAssembly"
            echo ""
            echo "Flake tips:"
            echo "   First run is slower (downloads + lock)."
            echo "   For faster iterations: nix develop --impure ./nix"
            echo "   Ensure binary caches are enabled in your Nix config."
            echo ""
          '';
        };
        devShells.aarch64 = import ./cross-shell-aarch64.nix { pkgs = pkgsAarch64; };
        devShells.windows = import ./cross-shell-windows.nix { inherit pkgs autoLayoutDicts; };
        devShells.wasm = import ./cross-shell-wasm.nix { pkgs = pkgsWasm; };
      }
    );
}
