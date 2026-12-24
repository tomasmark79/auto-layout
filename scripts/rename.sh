#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

usage() {
  echo "Usage: $(basename "$0") [options] <NewName> [NewLibName] [NewNamespace]"
  echo "Options:"
  echo "  --app-name <name>   Override new binary/package name (lowercase NewName by default)"
  echo "  --old-name <name>   Override current display project name (auto-detected by default)"
  echo "  --old-app <name>    Override current binary/package name (auto-detected by default)"
  echo "  --old-lib <name>    Override current library name (auto-detected by default)"
  echo "  --old-ns <name>     Override current namespace (auto-detected by default)"
  echo "Examples:"
  echo "  $(basename "$0") MyApp"
  echo "  $(basename "$0") MyApp MyAppLib myapp"
  echo "  $(basename "$0") --app-name my-app MyApp MyAppLib myapp"
}

get_current_app_name() {
  local name
  name=$(grep -m1 -E "project\(['\"][^'\"]+['\"]" "$PROJECT_ROOT/meson.build" 2>/dev/null \
    | sed -E "s/.*project\(['\"]([^'\"]+)['\"].*/\1/")
  if [[ -z "$name" ]]; then
    name="nixoncpp"
  fi
  echo "$name"
}

get_current_lib_name() {
  local name
  name=$(grep -m1 -E "^lib_name[[:space:]]*=[[:space:]]*['\"][^'\"]+['\"]" "$PROJECT_ROOT/meson.build" 2>/dev/null \
    | sed -E "s/^lib_name[[:space:]]*=[[:space:]]*['\"]([^'\"]+)['\"].*/\1/")
  if [[ -n "$name" ]]; then
    echo "$name"
    return
  fi
  name="$(get_current_app_name)Lib"
  echo "$name"
}

get_current_project_name() {
  local name
  name=$(grep -m1 -E '^PROJECT_NAME[[:space:]]*=[[:space:]]*"[^"]+"' "$PROJECT_ROOT/Doxyfile" 2>/dev/null \
    | sed -E 's/^PROJECT_NAME[[:space:]]*=[[:space:]]*"([^"]+)".*/\1/')
  if [[ -n "$name" ]]; then
    echo "$name"
    return
  fi
  local lib
  lib="$(get_current_lib_name)"
  if [[ "$lib" == *Lib && "${#lib}" -gt 3 ]]; then
    echo "${lib%Lib}"
    return
  fi
  get_current_app_name
}

get_current_namespace() {
  local lib header name
  lib="$(get_current_lib_name)"
  header="$PROJECT_ROOT/include/${lib}/${lib}.hpp"
  if [[ -f "$header" ]]; then
    name=$(grep -m1 -E '^[[:space:]]*namespace[[:space:]]+[A-Za-z_][A-Za-z0-9_]*' "$header" 2>/dev/null \
      | sed -E 's/^[[:space:]]*namespace[[:space:]]+([A-Za-z_][A-Za-z0-9_]*).*/\1/')
    if [[ -n "$name" ]]; then
      echo "$name"
      return
    fi
  fi
  get_current_app_name | tr '[:upper:]' '[:lower:]' | tr -cd 'a-z0-9_'
}

NEW_APP_OVERRIDE=""
OLD_NAME_OVERRIDE=""
OLD_APP_OVERRIDE=""
OLD_LIB_OVERRIDE=""
OLD_NS_OVERRIDE=""

require_option_value() {
  if [[ $# -lt 2 || -z "$2" ]]; then
    echo "Error: option '$1' requires a value." >&2
    usage >&2
    exit 1
  fi
}

parse_args() {
  local args=()
  while [[ $# -gt 0 ]]; do
    case "$1" in
      --app-name)
        require_option_value "$1" "${2:-}"
        NEW_APP_OVERRIDE="$2"
        shift 2
        ;;
      --old-name)
        require_option_value "$1" "${2:-}"
        OLD_NAME_OVERRIDE="$2"
        shift 2
        ;;
      --old-app)
        require_option_value "$1" "${2:-}"
        OLD_APP_OVERRIDE="$2"
        shift 2
        ;;
      --old-lib)
        require_option_value "$1" "${2:-}"
        OLD_LIB_OVERRIDE="$2"
        shift 2
        ;;
      --old-ns)
        require_option_value "$1" "${2:-}"
        OLD_NS_OVERRIDE="$2"
        shift 2
        ;;
      -h|--help)
        usage
        exit 0
        ;;
      *)
        args+=("$1")
        shift
        ;;
    esac
  done

  CHAIN_LIST=("${args[@]}")
}

FILES=(
  "meson.build"
  "meson_options.txt"
  "Makefile"
  "README.md"
  "Doxyfile"
  "nix/flake.nix"
  ".devcontainer/devcontainer.json"
  ".vscode/launch.json"
  ".vscode/launch-windows.json"
  "assets/index.html"
  "assets/customstrings.json"
  "docs/architecture.html"
  "docs/architecture.svg"
  "docs/build-targets.md"
  "docs/debugging.md"
  "docs/development-tools.md"
  "tests/meson.build"
)

replace_in_file() {
  local file="$1"
  local search="$2"
  local replace="$3"

  if [[ ! -f "$file" ]]; then
    return 0
  fi

  python3 - <<'PY' "$file" "$search" "$replace"
import io
import sys
from pathlib import Path

path = Path(sys.argv[1])
search = sys.argv[2]
replace = sys.argv[3]

text = path.read_text(encoding="utf-8")
new_text = text.replace(search, replace)
if new_text != text:
    path.write_text(new_text, encoding="utf-8")
PY
}

replace_all_in_file() {
  local file="$1"
  shift

  if [[ ! -f "$file" ]]; then
    return 0
  fi

  python3 - <<'PY' "$file" "$@"
import re
import sys
from pathlib import Path

path = Path(sys.argv[1])
raw = sys.argv[2:]
pairs = [(raw[i], raw[i + 1]) for i in range(0, len(raw) - 1, 2)]

if not any(old and old != new for old, new in pairs):
    raise SystemExit(0)

# Keep unchanged keys (e.g. old_lib == new_lib) in the mapping so longer
# tokens match themselves and are not partially rewritten by shorter keys,
# while never letting an unchanged pair overwrite an actual rename for the same key.
mapping = {old: new for old, new in pairs if old and old != new}
for old, new in pairs:
    if old:
        mapping.setdefault(old, new)

pattern = re.compile("|".join(re.escape(key) for key in sorted(mapping, key=len, reverse=True)))
text = path.read_text(encoding="utf-8")
new_text = pattern.sub(lambda m: mapping[m.group(0)], text)
if new_text != text:
    path.write_text(new_text, encoding="utf-8")
PY
}

move_if_exists() {
  local src="$1"
  local dst="$2"

  if [[ "$src" == "$dst" ]]; then
    return 0
  fi

  if [[ -e "$src" && ! -e "$dst" ]]; then
    mkdir -p "$(dirname "$dst")"
    mv "$src" "$dst"
  fi
}

rename_once() {
  local NEW_NAME="$1"
  local NEW_LIB="${2:-${NEW_NAME}Lib}"
  local NEW_APP="${NEW_APP_OVERRIDE:-$(echo "$NEW_NAME" | tr '[:upper:]' '[:lower:]')}"
  local NEW_NS="${3:-$(echo "$NEW_NAME" | tr '[:upper:]' '[:lower:]' | tr -cd 'a-z0-9_')}"

  if [[ "$NEW_APP" == "default" ]]; then
    echo "Error: binary/package name 'default' conflicts with Nix flake packages.default / apps.default." >&2
    exit 1
  fi
  if [[ ! "$NEW_APP" =~ ^[a-zA-Z_][a-zA-Z0-9_-]*$ ]]; then
    echo "Error: invalid binary/package name '$NEW_APP' (must match ^[a-zA-Z_][a-zA-Z0-9_-]*$ for Nix flake attributes)." >&2
    exit 1
  fi

  local OLD_NAME
  local OLD_APP
  local OLD_LIB
  local OLD_NS
  OLD_NAME="${OLD_NAME_OVERRIDE:-$(get_current_project_name)}"
  OLD_APP="${OLD_APP_OVERRIDE:-$(get_current_app_name)}"
  OLD_LIB="${OLD_LIB_OVERRIDE:-$(get_current_lib_name)}"
  OLD_NS="${OLD_NS_OVERRIDE:-$(get_current_namespace)}"

  local OLD_LOGO="${OLD_NAME}Logo.svg"
  local NEW_LOGO="${NEW_NAME}Logo.svg"

  local FILES_LOCAL=(
    "${FILES[@]}"
  )

  pushd "$PROJECT_ROOT" >/dev/null

  for f in "${FILES_LOCAL[@]}"; do
    replace_all_in_file "$f" "$OLD_LOGO" "$NEW_LOGO" "$OLD_LIB" "$NEW_LIB" "$OLD_NAME" "$NEW_NAME" "$OLD_APP" "$NEW_APP"
  done

  # Update namespaces and identifiers in source/include/tests trees
  while IFS= read -r -d '' f; do
    if [[ "$f" == "src/app/Application.cpp" && ( "$OLD_APP" != "$OLD_NS" || "$NEW_APP" != "$NEW_NS" ) ]]; then
      replace_in_file "$f" "const std::string appName = \"${OLD_APP}\";" "const std::string appName = \"__RENAME_APP_NAME__\";"
      replace_all_in_file "$f" "$OLD_LOGO" "$NEW_LOGO" "$OLD_LIB" "$NEW_LIB" "$OLD_NAME" "$NEW_NAME" "$OLD_NS" "$NEW_NS"
      replace_in_file "$f" "const std::string appName = \"__RENAME_APP_NAME__\";" "const std::string appName = \"${NEW_APP}\";"
    else
      replace_all_in_file "$f" "$OLD_LOGO" "$NEW_LOGO" "$OLD_LIB" "$NEW_LIB" "$OLD_NAME" "$NEW_NAME" "$OLD_NS" "$NEW_NS"
    fi
  done < <(find include src tests -type f \( -name "*.hpp" -o -name "*.h" -o -name "*.cpp" \) -print0)

  # Rename assets file if present
  if [[ "$OLD_NAME" != "$NEW_NAME" && -f "assets/${OLD_NAME}Logo.svg" ]]; then
    mv "assets/${OLD_NAME}Logo.svg" "assets/${NEW_NAME}Logo.svg"
  fi

  # Rename include directory if present
  if [[ "$OLD_LIB" != "$NEW_LIB" && -d "include/${OLD_LIB}" ]]; then
    mv "include/${OLD_LIB}" "include/${NEW_LIB}"
  fi

  # Rename library files if present
  move_if_exists "include/${OLD_LIB}/${OLD_LIB}.hpp" "include/${NEW_LIB}/${NEW_LIB}.hpp"
  move_if_exists "include/${NEW_LIB}/${OLD_LIB}.hpp" "include/${NEW_LIB}/${NEW_LIB}.hpp"
  move_if_exists "src/lib/${OLD_LIB}.cpp" "src/lib/${NEW_LIB}.cpp"

  popd >/dev/null

  echo "✓ Renamed template to:"
  echo "  Project:   $NEW_NAME"
  echo "  Binary:    $NEW_APP"
  echo "  Library:   $NEW_LIB"
  echo "  Namespace: $NEW_NS"

}

parse_args "$@"

if [[ ${#CHAIN_LIST[@]} -eq 0 ]]; then
  usage
  exit 1
fi

rename_once "${CHAIN_LIST[0]}" "${CHAIN_LIST[1]:-}" "${CHAIN_LIST[2]:-}"
