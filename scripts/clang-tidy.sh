#!/bin/bash

print_help() {
  cat <<'EOF'
Usage: clang-tidy.sh [--warnings] [file...]

Runs clang-tidy on the package's C++, Objective-C++ and Objective-C, from the
package directory (`pnpm lint:cpp`), or only on the named files.

Each file is linted with the first compile database that has it:
  common/cpp and iOS: the package's clangd CMake project, regenerated on every run
    (about a second). iOS needs the example app's Pods, installed and up to date.
  Android: what Gradle wrote (android/.cxx) in the last Android build of the example
    app, or in `pnpm setup:clangd:android`, which only configures the native projects.
    The package's own database, then the app's for code only the app compiles, such as
    worklets' NativeAudioWorkletsModule.cpp (needs folly).
A missing or outdated native setup is a warning that names the files it leaves out,
the reason and the command that fixes it. Files that do not compile are listed apart
from the check errors, with the database they came from.

Only files tracked by git (never build output or generated code). Headers are
linted through the files that include them; a short list in the script names the
few that nothing includes. Skipped: vendored code, C files, ios/spm.
Config: the root .clang-tidy, plus common/cpp/test/.clang-tidy and ios/.clang-tidy.

With CHECK_SCOPE=staged (the pre-commit hook) and no files, lints what the staged
changes can affect: only the staged .cpp/.mm/.m files, or the whole package when a
header, a .clang-tidy, this script or the clangd CMakeLists.txt is staged (they are
part of every file's input). Nothing C++ staged: nothing to do.

Errors fail the run. Warnings are counted per check; --warnings lists them.

Environment:
  CLANG_TIDY   clang-tidy binary (default: PATH, then Homebrew's llvm)
  CHECK_SCOPE  staged: lint what the staged changes can affect (see above)
  NO_COLOR     no colours; otherwise they are on for a terminal, FORCE_COLOR and
               GitHub Actions
EOF
}

set -euo pipefail

LIST_WARNINGS=false
while [[ $# -gt 0 ]]; do
  case "$1" in
    -h | --help)
      print_help
      exit 0
      ;;
    --warnings) LIST_WARNINGS=true ;;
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
# else, so a staged source file can change only its own results (the only sources that
# include another, ios/spm's wrappers, are not linted). A header, a config,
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
  done < <(git diff --cached --name-only --no-relative -z)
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

CLANG_TIDY_BIN="$(find_clang_tidy)"

if ! command -v cmake >/dev/null; then
  report error "cmake not found (install it, e.g. \`brew install cmake\`); it writes the compile database"
  exit 1
fi
if [[ ! -f "$DB" ]]; then
  echo "writing the compile database for the first time, this can take a minute" >&2
fi
if ! generate_output="$(bash "${CLANGD_DIR}/generate-and-copy.sh" --package-only 2>&1)"; then
  echo "$generate_output" >&2
  report error "could not write the compile database (output above)"
  exit 1
fi

# Prints "<database dir><TAB><file>" per file to lint, each from the first database that
# compiles it: the named files, or every one. Reports on stderr the files it leaves out.
lintable_files() {
  python3 - "$PACKAGE_DIR" "$DB" "$@" <<'PY'
import collections, filecmp, glob, json, os, shlex, subprocess, sys

color = os.environ.get("COLOR_STDERR") == "true"
def paint(code, text):
    return f"\033[{code}m{text}\033[0m" if color else text

package_dir = os.path.realpath(sys.argv[1])
clangd_db = sys.argv[2]
requested = {os.path.realpath(name) for name in sys.argv[3:]}
top = os.path.realpath(subprocess.run(
    ["git", "rev-parse", "--show-toplevel"], cwd=package_dir, capture_output=True, text=True, check=True,
).stdout.strip())
example_app = os.path.join(top, "apps/fabric-example")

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
standalone_headers = {os.path.join(top, name) for name in standalone_headers}


def ios_problem():
    """Why the clangd database can't be used for iOS files, and the command that fixes it."""
    pod_install = "run `cd apps/fabric-example/ios && bundle exec pod install`"
    manifest = os.path.join(example_app, "ios/Pods/Manifest.lock")
    if "OBJCXX" not in open(os.path.join(package_dir, "common/cpp/clangd/CMakeLists.txt")).read():
        return "this package's clangd CMake project has no iOS target", "none yet, the target has to be added"
    if sys.platform != "darwin":
        return "iOS is linted only on macOS", "run it on a Mac"
    if not os.path.exists(manifest):
        return "the example app's Pods are not installed", pod_install
    if not filecmp.cmp(manifest, os.path.join(example_app, "ios/Podfile.lock"), shallow=False):
        return "the example app's installed Pods don't match its Podfile.lock", pod_install
    return None


def gradle_databases(directory):
    """Gradle writes one database per variant and ABI; the newest comes first."""
    databases = glob.glob(os.path.join(directory, ".cxx/*/*/arm64-v8a/compile_commands.json"))
    return sorted(databases, key=os.path.getmtime, reverse=True)


def missing_include_folder(entry):
    """
    The first include folder of a compile command that doesn't exist. The native build
    names versioned folders (node_modules/.pnpm/<name>@<version>_<hash>) and generated
    ones, which an install or a clean replaces.
    """
    arguments = shlex.split(entry["command"])
    for index, argument in enumerate(arguments):
        if argument in ("-I", "-isystem"):
            folder = arguments[index + 1]
        elif argument.startswith("-I"):
            folder = argument[2:]
        else:
            continue
        folder = os.path.normpath(os.path.join(entry["directory"], folder))
        if not os.path.isdir(folder):
            return folder
    return None


ios = ios_problem()
gradle_dbs = [
    *gradle_databases(os.path.join(package_dir, "android")),
    *gradle_databases(os.path.join(example_app, "android/app")),
]

tracked = {
    os.path.realpath(os.path.join(top, name))
    for name in subprocess.run(
        ["git", "ls-files", "-z", "--full-name", "--", *(f"*{ext}" for ext in extensions)],
        cwd=package_dir, capture_output=True, text=True, check=True,
    ).stdout.split("\0")
    if name
}
def is_linted(path):
    return (path in tracked and (path.endswith(translation_units) or path in standalone_headers)
            and not any(part in path for part in excluded))

seen = set()
outdated = {}
for db_path in (clangd_db, *gradle_dbs):
    for entry in json.load(open(db_path)):
        path = os.path.realpath(os.path.join(entry["directory"], entry["file"]))
        if path in seen or not is_linted(path) or (requested and path not in requested):
            continue
        if db_path == clangd_db:
            if path.endswith(not_from_clangd) or (ios and path.startswith(package_dir + "/ios/")):
                continue
        elif missing := missing_include_folder(entry):
            outdated.setdefault(path, missing)
            continue
        seen.add(path)
        print(f"{os.path.dirname(db_path)}\t{path}")


def android_problem(path):
    if path in outdated:
        return f"the last Android build used a folder that no longer exists: {os.path.relpath(outdated[path], top)}"
    if gradle_dbs:
        return "the last Android build doesn't have them"
    return "there is no Android build of the example app"


not_linted = collections.defaultdict(list)
for path in sorted(requested or tracked):
    if path in seen:
        continue
    relative = os.path.relpath(path, package_dir)
    if not is_linted(path):
        if requested:
            why = "only tracked .cpp, .mm and .m files are linted, and not vendored code"
            fix = "`git add` a new file; for a header, name a file that includes it"
            not_linted["named", why, fix].append(relative)
    elif relative.startswith("ios/"):
        not_linted["iOS", *(ios or ("the clangd CMake project leaves them out", "add them to it"))].append(relative)
    elif relative.startswith(("android/src/main/cpp/", "common/cpp/")):
        # What the clangd project leaves out of common/cpp is compiled only for Android.
        group = "Android" if relative.startswith("android/") else "common/cpp"
        not_linted[group, android_problem(path), "run `pnpm setup:clangd:android`"].append(relative)

# Why and fix have lines of their own: a task runner may cut long ones.
for (group, why, fix), files in not_linted.items():
    label = paint("1;33", "warning:")
    print(f"{label} {len(files)} {group} {'file' if len(files) == 1 else 'files'} not linted", file=sys.stderr)
    print(f"  why: {why}\n  fix: {fix}", file=sys.stderr)
    for name in files:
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
lintable="$(lintable_files "$@")"
if [[ -n "$lintable" ]]; then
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

# Until these compile, whatever else is reported for the same files may be bogus.
for database, diagnostics in does_not_compile.items():
    fix = ("the code does not compile" if database == clangd_database
           else "the code does not compile, or the Android compile commands are outdated "
                "(run `pnpm setup:clangd:android`)")
    print(f"\n{paint('COLOR_STDOUT', '1;31', 'error:')} {fix} ({len(diagnostics)} compile errors, "
          f"with the compile commands in {database}):")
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
