#!/bin/bash

print_help() {
  cat <<'EOF'
Usage: clang-tidy.sh [--warnings] [--verbose] [file...]

Runs clang-tidy on the package's C++, Objective-C++ and Objective-C, from the
package directory (`pnpm lint:cpp`). With files, checks only those in a compile
database.

Compile databases, in order; each file is linted from the first that has it:
  the clangd CMake project (`pnpm setup:clangd`): common/cpp, and iOS when the
    example app's Pods are installed
  the package's Gradle database (android/.cxx): its Android code
  the example app's Gradle database: code only the app compiles for Android, such
    as worklets' NativeAudioWorkletsModule.cpp (needs folly)
The Gradle databases exist after an Android build of the example app. Files under
common/cpp, ios and android/src/main/cpp that no database has are skipped, and the
run names them. A database older than the installed dependencies (the last
`pnpm install` that changed them) points at folders that may be gone: the clangd one
stops the run, a Gradle one is skipped with a warning. Files that do not compile are
listed apart from the check errors, with the database they came from.

Only files tracked by git (never build output or generated code). Headers are
linted through the files that include them; a short list in the script names the
few that nothing includes. Skipped: vendored code, C files, ios/spm.
Config: the root .clang-tidy, plus common/cpp/test/.clang-tidy and ios/.clang-tidy.

With CHECK_SCOPE=staged (the pre-commit hook) and no files, lints what the staged
changes can affect: only the staged .cpp/.mm/.m files, or the whole package when a
header, a .clang-tidy, this script or the clangd CMakeLists.txt is staged (they are
part of every file's input). Nothing C++ staged: nothing to do.

Errors fail the run. Warnings are counted per check; --warnings lists them.
Files that were not linted are counted per platform; --verbose lists them.

On CI the clangd database is regenerated each run.

Environment:
  CLANG_TIDY   clang-tidy binary (default: PATH, then Homebrew's llvm)
  CHECK_SCOPE  staged: lint what the staged changes can affect (see above)
  NO_COLOR     no colours; otherwise they are on for a terminal, FORCE_COLOR and
               GitHub Actions
EOF
}

set -euo pipefail

LIST_WARNINGS=false
VERBOSE=false
while [[ $# -gt 0 ]]; do
  case "$1" in
    -h | --help)
      print_help
      exit 0
      ;;
    --warnings) LIST_WARNINGS=true ;;
    --verbose) VERBOSE=true ;;
    *) break ;;
  esac
  shift
done

# Colours on a terminal, and where logs render them (FORCE_COLOR, GitHub Actions).
use_color() {
  [[ -z "${NO_COLOR:-}" ]] &&
    { [[ -t "$1" ]] || [[ -n "${FORCE_COLOR:-}" && "$FORCE_COLOR" != "0" ]] || [[ "${GITHUB_ACTIONS:-}" == "true" ]]; }
}
COLOR_STDOUT=false
COLOR_STDERR=false
if use_color 1; then COLOR_STDOUT=true; fi
if use_color 2; then COLOR_STDERR=true; fi
export COLOR_STDOUT COLOR_STDERR

# report error|warning <message>, on stderr.
report() {
  local label="$1:" color='1;33'
  if [[ "$1" == "error" ]]; then color='1;31'; fi
  if $COLOR_STDERR; then label=$'\e['"${color}m${label}"$'\e[0m'; fi
  echo "${label} $2" >&2
}

# clang-tidy analyses each .cpp/.mm/.m with what it includes and its flags, and nothing
# else, so a staged source file can change only its own results. A header, a config,
# this script or the CMake project that writes the flags is input to every file.
select_staged_files() {
  local prefix path relative full_run=false
  prefix="$(git rev-parse --show-prefix)"
  staged_units=()
  while IFS= read -r -d '' path; do
    case "$path" in
      .clang-tidy | scripts/clang-tidy.sh) full_run=true ;;
      "$prefix"*)
        relative="${path#"$prefix"}"
        case "$relative" in
          *.clang-tidy | common/cpp/clangd/CMakeLists.txt) full_run=true ;;
          common/cpp/* | ios/* | android/src/main/cpp/*)
            case "$relative" in
              *.h | *.hpp) full_run=true ;;
              *.cpp | *.mm | *.m) if [[ -f "$relative" ]]; then staged_units+=("$relative"); fi ;;
            esac
            ;;
        esac
        ;;
    esac
  done < <(git diff --cached --name-only -z)
  if $full_run; then
    echo "staged: a header or the clang-tidy setup changed; linting the whole package" >&2
    staged_units=()
    return 0
  fi
  [[ ${#staged_units[@]} -gt 0 ]]
}

if [[ "${CHECK_SCOPE:-}" == "staged" && $# -eq 0 ]]; then
  if ! select_staged_files; then
    exit 0
  fi
  if [[ ${#staged_units[@]} -gt 0 ]]; then
    set -- "${staged_units[@]}"
  fi
fi
FILE_ARGUMENTS=$#

PACKAGE_DIR="$(pwd)"
CLANGD_DIR="${PACKAGE_DIR}/common/cpp/clangd"
DB="${CLANGD_DIR}/build/compile_commands.json"

find_clang_tidy() {
  if [[ -n "${CLANG_TIDY:-}" ]]; then
    echo "$CLANG_TIDY"
  elif command -v clang-tidy >/dev/null; then
    command -v clang-tidy
  elif command -v brew >/dev/null && [[ -x "$(brew --prefix llvm 2>/dev/null)/bin/clang-tidy" ]]; then
    echo "$(brew --prefix llvm)/bin/clang-tidy"
  else
    report error "clang-tidy not found (install LLVM, e.g. \`brew install llvm\`, or set CLANG_TIDY)"
    return 1
  fi
}

if [[ ! -d "$CLANGD_DIR" ]]; then
  report error "${CLANGD_DIR} not found; run this from a package with a clangd CMake project"
  exit 1
fi

REPO_ROOT="$(git rev-parse --show-toplevel)"
# pnpm rewrites it only when an install changes the resolved dependencies.
INSTALLED_DEPENDENCIES="${REPO_ROOT}/node_modules/.pnpm/lock.yaml"

# A database written before the last install can name include folders the install
# replaced (node_modules/.pnpm/<name>@<version>_<hash>/...).
older_than_dependencies() {
  [[ -f "$INSTALLED_DEPENDENCIES" && "$INSTALLED_DEPENDENCIES" -nt "$1" ]]
}

if [[ "${CI:-}" == "true" ]]; then
  bash "${CLANGD_DIR}/generate-and-copy.sh" >&2
elif [[ ! -f "$DB" ]]; then
  report error "${DB} not found; run \`pnpm setup:clangd\` once"
  exit 1
elif older_than_dependencies "$DB"; then
  report error "${DB} is older than the installed dependencies; run \`pnpm setup:clangd\`"
  exit 1
fi

# Gradle writes one database per variant and ABI; the newest arm64 one is current.
newest_gradle_db() {
  local newest="" candidate
  for candidate in "$1"/.cxx/*/*/arm64-v8a/compile_commands.json; do
    if [[ -f "$candidate" && (-z "$newest" || "$candidate" -nt "$newest") ]]; then
      newest="$candidate"
    fi
  done
  echo "$newest"
}
# The package's own native build, and the example app, which also compiles code
# the package has no Android build for (worklets' C++).
PACKAGE_GRADLE_DB="$(newest_gradle_db "${PACKAGE_DIR}/android")"
APP_GRADLE_DB="$(newest_gradle_db "${REPO_ROOT}/apps/fabric-example/android/app")"
for gradle_db in PACKAGE_GRADLE_DB APP_GRADLE_DB; do
  if [[ -n "${!gradle_db}" ]] && older_than_dependencies "${!gradle_db}"; then
    report warning "skipping ${!gradle_db}: the Android build is older than the installed dependencies; build the example app for Android again"
    printf -v "$gradle_db" '%s' ""
  fi
done

CLANG_TIDY_BIN="$(find_clang_tidy)"

# Prints "<database dir><TAB><file>" per lintable file, each from the first database
# that compiles it, then names on stderr the tracked sources no database covers.
lintable_files() {
  python3 - "$VERBOSE" "$FILE_ARGUMENTS" "$PACKAGE_DIR" "$DB" "$PACKAGE_GRADLE_DB" "$APP_GRADLE_DB" <<'PY'
import json, os, subprocess, sys

verbose = sys.argv.pop(1) == "true"
# With files named, the caller reports the ones it could not lint.
whole_package = sys.argv.pop(1) == "0"
color = os.environ.get("COLOR_STDERR") == "true"
def paint(code, text):
    return f"\033[{code}m{text}\033[0m" if color else text

package_dir = os.path.realpath(sys.argv[1])
clangd_db = sys.argv[2]
databases = [db for db in sys.argv[2:] if db]
# Vendored code; build output and generated code are never tracked, so they drop out below.
excluded = ("/audioapi/libs/", "/audioapi/external/", "/dsp/r8brain/", "/ios/spm/")
# Needs folly, which the clangd project finds only through the example app's Pods:
# take it from the app's Gradle database instead, so a run without Pods (CI) skips it.
not_from_clangd = ("/audioworklets/NativeAudioWorkletsModule.cpp",)
extensions = (".cpp", ".h", ".hpp", ".mm", ".m")
translation_units = (".cpp", ".mm", ".m")
# A header is linted inside every file that includes it (HeaderFilterRegex), so its
# own database entry would only analyse it again: header entries are skipped, except
# for the headers no file of their package includes.
standalone_headers = {
    # The extension API: only other packages include it.
    "packages/react-native-audio-api/common/cpp/audioapi/compatibility/StableAPI.h",
    # Nothing includes it.
    "packages/react-native-audio-api/common/cpp/audioapi/utils/Benchmark.hpp",
}
linted_dirs = ("common/cpp/", "ios/", "android/src/main/cpp/")

top = subprocess.run(["git", "rev-parse", "--show-toplevel"], cwd=package_dir,
                     capture_output=True, text=True, check=True).stdout.strip()
standalone_headers = {os.path.realpath(os.path.join(top, name)) for name in standalone_headers}
tracked = {
    os.path.realpath(os.path.join(top, name))
    for name in subprocess.run(
        ["git", "ls-files", "-z", "--full-name", "--", *(f"*{ext}" for ext in extensions)],
        cwd=package_dir, capture_output=True, text=True, check=True,
    ).stdout.split("\0")
    if name
}

seen = set()
for db_path in databases:
    database_dir = os.path.dirname(db_path)
    for entry in json.load(open(db_path)):
        path = os.path.realpath(os.path.join(entry["directory"], entry["file"]))
        if not path.startswith(package_dir + "/") or any(part in path for part in excluded):
            continue
        if db_path == clangd_db and path.endswith(not_from_clangd):
            continue
        if path not in tracked or path in seen:
            continue
        if not path.endswith(translation_units) and path not in standalone_headers:
            continue
        seen.add(path)
        print(f"{database_dir}\t{path}")

pods_xcconfig = os.path.join(top, "apps/fabric-example/ios/Pods/Target Support Files/"
                             "Pods-FabricExample/Pods-FabricExample.debug.xcconfig")
clangd_cmake = os.path.join(package_dir, "common/cpp/clangd/CMakeLists.txt")
if "OBJCXX" not in open(clangd_cmake).read():
    ios_hint = "this package's clangd CMake project has no iOS target yet"
elif sys.platform != "darwin":
    ios_hint = "iOS is linted only on macOS"
elif not os.path.exists(pods_xcconfig):
    ios_hint = ("the example app's Pods are not installed; run `pod install` in "
                "apps/fabric-example/ios, then `pnpm setup:clangd`")
else:
    ios_hint = "the clangd database predates the Pods; run `pnpm setup:clangd`"
android_hint = ("no current Android build of the example app (none yet, or older than the "
                "installed dependencies); build it to lint these")
hints = {
    "ios/": ("iOS", ios_hint),
    "android/src/main/cpp/": ("Android", android_hint),
    # Compiled only for Android, e.g. code that needs folly.
    "common/cpp/": ("common/cpp", android_hint),
}
missing = {prefix: [] for prefix in linted_dirs}
for path in sorted(tracked):
    if not path.endswith(translation_units) and path not in standalone_headers:
        continue
    relative = os.path.relpath(path, package_dir)
    prefix = next((p for p in linted_dirs if relative.startswith(p)), None)
    if prefix and path not in seen and not any(part in path for part in excluded):
        missing[prefix].append(relative)
for prefix, files in missing.items():
    if not files or not whole_package:
        continue
    platform, hint = hints[prefix]
    listing = "" if verbose else paint("2", " (--verbose lists them)")
    files_word = "file" if len(files) == 1 else "files"
    print(f"{paint('1;33', 'warning:')} {len(files)} {platform} {files_word} not linted: {hint}{listing}",
          file=sys.stderr)
    if verbose:
        for name in sorted(files):
            print(paint("2", f"  {name}"), file=sys.stderr)
PY
}

databases=()
files=()
add_file() {
  databases+=("$1")
  files+=("$2")
}
# An assignment, not a process substitution, so a failed listing (e.g. a truncated
# database) stops the run instead of linting nothing and passing.
lintable="$(lintable_files)"
if [[ $# -gt 0 ]]; then
  not_linted=()
  for file in "$@"; do
    path="$(cd "$(dirname "$file")" && pwd)/$(basename "$file")"
    database="$(awk -F '\t' -v path="$path" '$2 == path { print $1; exit }' <<<"$lintable")"
    if [[ -n "$database" ]]; then
      add_file "$database" "$path"
    else
      not_linted+=("$file")
    fi
  done
  if [[ ${#not_linted[@]} -gt 0 ]]; then
    report warning "not linted, no compile commands (a missing or stale Android build, or no Pods): ${not_linted[*]}"
  fi
elif [[ -n "$lintable" ]]; then
  while IFS=$'\t' read -r database path; do
    add_file "$database" "$path"
  done <<<"$lintable"
fi

if [[ ${#files[@]} -eq 0 ]]; then
  exit 0
fi

echo "clang-tidy ($("$CLANG_TIDY_BIN" --version | grep -o 'version [0-9.]*')): ${#files[@]} files" >&2

# One output file per database, numbered, so the summary can say which database a
# file that does not compile came from.
OUTPUT_DIR="$(mktemp -d)"
trap 'rm -r "$OUTPUT_DIR"' EXIT

# One parallel run per database, since `-p` names a single one.
status=0
run=0
while IFS= read -r database; do
  run=$((run + 1))
  echo "$database" >"${OUTPUT_DIR}/${run}.database"
  for i in "${!files[@]}"; do
    if [[ "${databases[$i]}" == "$database" ]]; then
      printf '%s\0' "${files[$i]}"
    fi
  done |
    xargs -0 -n 4 -P "$(sysctl -n hw.ncpu 2>/dev/null || nproc)" \
      "$CLANG_TIDY_BIN" -p "$database" --quiet >>"${OUTPUT_DIR}/${run}.log" 2>&1 || status=$?
done < <(printf '%s\n' "${databases[@]}" | sort -u)

python3 - "$OUTPUT_DIR" "$LIST_WARNINGS" "${CLANGD_DIR}/build" <<'PY'
import collections, glob, os, re, sys

output_dir, list_warnings, clangd_database = sys.argv[1], sys.argv[2] == "true", sys.argv[3]
def paint(stream, code, text):
    return f"\033[{code}m{text}\033[0m" if os.environ.get(stream) == "true" else text
header = re.compile(r"^(/[^:]+:\d+:\d+): (warning|error): .* \[([^\]]+)\]$")
noise = ("Error while processing", "Suppressed", "Use -header-filter", "Found compiler error")

# A diagnostic is its first line plus the excerpt and notes below it.
blocks = []
for log in sorted(glob.glob(os.path.join(output_dir, "*.log"))):
    database = open(log.removesuffix(".log") + ".database").read().strip()
    current = None
    for line in open(log, errors="replace"):
        match = header.match(line.rstrip("\n"))
        if match:
            current = [database, match.group(1), match.group(2), match.group(3), [line]]
            blocks.append(current)
        elif current is not None and not line.startswith(noise):
            current[4].append(line)

seen, errors, warnings = set(), [], []
does_not_compile = collections.defaultdict(list)
for database, location, severity, checks, lines in blocks:
    key = (location, checks)
    if key in seen:
        continue
    seen.add(key)
    if checks == "clang-diagnostic-error":
        does_not_compile[database].append(lines)
    elif severity == "error":
        errors.append((checks, lines))
    else:
        warnings.append((checks, lines))

if list_warnings:
    for _, lines in warnings:
        sys.stdout.write("".join(lines))
for _, lines in errors:
    sys.stdout.write("".join(lines))

# A file that does not compile almost always means the database is wrong, not the code.
for database, diagnostics in does_not_compile.items():
    fix = ("run `pnpm setup:clangd`" if database == clangd_database
           else "build the example app for Android again")
    print(f"\n{paint('COLOR_STDOUT', '1;31', 'error:')} {len(diagnostics)} compile errors with the "
          f"compile commands in {database}; the database is likely out of date or incomplete ({fix}):")
    for lines in diagnostics:
        sys.stdout.write("".join(lines))

if warnings:
    per_check = collections.Counter(
        check for checks, _ in warnings for check in checks.split(",") if check != "-warnings-as-errors"
    )
    summary = ", ".join(f"{check} {count}" for check, count in per_check.most_common())
    print(f"{len(warnings)} warnings (not failing; --warnings lists them): {summary}", file=sys.stderr)
compile_errors = sum(len(diagnostics) for diagnostics in does_not_compile.values())
totals = f"{len(errors)} errors, {compile_errors} compile errors"
print(paint("COLOR_STDERR", "1;31", totals) if errors or compile_errors else totals, file=sys.stderr)
PY

if [[ $status -ne 0 ]] && ! grep -qsE ': error: ' "$OUTPUT_DIR"/*.log; then
  # Failed without a diagnostic (crash, bad flags).
  cat "$OUTPUT_DIR"/*.log >&2
fi
exit $status
