#!/bin/sh

usage="Usage: $0 [-h|--help] [<options>] [<config>]"

# Default URLs and versions for the external toolchains.
#
mn_ver="11.0.0"
mn_url="https://dl.winehq.org/wine/wine-mono"
mw_url="https://github.com/mstorsjo/msvc-wine.git"

# Default cache and installation directories. The cache is per user, never a
# shared location like /tmp that other local users can plant files in.
#
cc_dir="${XDG_CACHE_HOME:-$HOME/.cache}/iw4x"
ca_dir="$cc_dir/msvc"
mi_dir="$HOME/.msvc"
wn_dir="$HOME/.wine"

# Build configuration (Debug or Release).
#
cfg="Debug"

# Local Sentry configuration file. See sentry.bash.example for details.
#
se_file="sentry.bash"

owd="$(pwd)"
prog="$0"

fail ()
{
  cd "$owd" || true
  exit 1
}

# Print diagnostics to stderr.
#
diag ()
{
  if test $# -eq 0; then
    echo 1>&2
  else
    echo "$*" 1>&2
  fi
}

error ()
{
  diag "error: $*"
  fail
}

# Execute a command and fail if it returns a non-zero exit status.
#
# Note that this function will execute a command with arguments that contain
# spaces but it will not print them as quoted (and neither does set -x).
#
run ()
{
  diag "+ $*"
  "$@"
  if test "$?" -ne 0; then
    fail
  fi
}

# Note that we only build the sources of OpenAssetTools that need none of its
# own submodules.
#
update_submodules ()
{
  run git submodule update --init
  run git submodule foreach --quiet \
    'test $sm_path = upstream/sentry-native || test $sm_path = upstream/oat || git submodule update --init --recursive'
}

# Check whether the specified command exists. If the hint is provided, print it
# alongside the error.
#
check_cmd () # <cmd> [<hint>]
{
  if ! command -v "$1" >/dev/null 2>&1; then
    diag "error: unable to execute $1: command not found"
    if test -n "$2"; then
      diag "  info: $2"
    fi
    fail
  fi
}

yes=
clean=
deps=true
submods=true
verb=
force=
to=300
cto=30
se_dsn=
se_set=
no_se=
se_up=
prof=

bcfg=

while test $# -ne 0; do
  case "$1" in
    -h|--help)
      diag
      diag "$usage"
      diag "Options:"
      diag "  --yes               Don't ask for confirmation before starting."
      diag "  --clean             Remove existing wine and msvc installations before starting."
      diag "  --no-deps           Don't install system dependencies."
      diag "  --no-submodules     Don't update git submodules."
      diag "  --force             Perform a full bootstrap even if the environment is ready."
      diag "  --verbose           Print commands before they are executed."
      diag "  --cache-dir <dir>   Directory to cache downloaded msvc components (\$XDG_CACHE_HOME/iw4x/msvc by default)."
      diag "  --msvc-dir <dir>    Directory to install the msvc toolchain (~/.msvc by default)."
      diag "  --wine-dir <dir>    Directory to use for the wine prefix (~/.wine by default)."
      diag "  --timeout <sec>     Network operations timeout in seconds (300 by default)."
      diag "  --sentry-dsn <url>  Submit crash reports to this Sentry DSN."
      diag "  --sentry-file <f>   Load the Sentry configuration from this file (sentry.bash by default)."
      diag "  --no-sentry         Compile out crash reporting even if a DSN is configured."
      diag "  --sentry-upload     Upload debug symbols and sources with sentry-cli after building."
      diag "  --profile           Build with Tracy (see README.md)."
      diag
      diag "By default this script will build the debug configuration."
      diag
      diag "If the package manager requires root permissions to install system"
      diag "dependencies, sudo(1) will be used by default."
      diag
      diag "Note also that <options> must come before the <config> argument."
      diag
      exit 0
      ;;
    --yes)
      yes=true
      shift
      ;;
    --clean)
      clean=true
      shift
      ;;
    --no-deps)
      deps=
      shift
      ;;
    --no-submodules)
      submods=
      shift
      ;;
    --force)
      force=true
      shift
      ;;
    --verbose)
      verb=true
      shift
      ;;
    --cache-dir)
      shift
      if test $# -eq 0; then
        error "directory expected after --cache-dir; run $prog -h for details"
      fi
      ca_dir="$1"
      shift
      ;;
    --msvc-dir)
      shift
      if test $# -eq 0; then
        error "directory expected after --msvc-dir; run $prog -h for details"
      fi
      mi_dir="$1"
      shift
      ;;
    --wine-dir)
      shift
      if test $# -eq 0; then
        error "directory expected after --wine-dir; run $prog -h for details"
      fi
      wn_dir="$1"
      shift
      ;;
    --timeout)
      shift
      if test $# -eq 0; then
        error "value in seconds expected after --timeout; run $prog -h for details"
      fi
      to="$1"
      shift
      ;;
    --sentry-dsn)
      shift
      if test $# -eq 0; then
        error "url expected after --sentry-dsn; run $prog -h for details"
      fi
      se_dsn="$1"
      shift
      ;;
    --sentry-file)
      shift
      if test $# -eq 0; then
        error "file expected after --sentry-file; run $prog -h for details"
      fi
      se_file="$1"
      se_set=true
      shift
      ;;
    --no-sentry)
      no_se=true
      shift
      ;;
    --sentry-upload)
      se_up=true
      shift
      ;;
    --profile)
      prof=true
      shift
      ;;
    -*)
      diag "error: unknown option '$1'"
      diag "  info: run 'sh $prog -h' for usage"
      fail
      ;;
    *)
      bcfg="$1"
      shift
      if test $# -ne 0; then
        diag "error: unexpected argument '$1'"
        diag "  info: options must come before the <config> argument"
        fail
      fi
      break
      ;;
  esac
done

if test -n "$bcfg"; then
  case "$bcfg" in
    debug|Debug)     cfg="Debug"   ;;
    release|Release) cfg="Release" ;;
    *)
      error "invalid build configuration '$bcfg' (expected debug or release)"
      ;;
  esac
fi

if test "$verb" = true; then
  set -x
fi

# Unless --yes was specified, ask the user whether to continue.
#
prompt ()
{
  while test -z "$yes"; do
    printf "Continue? [Y/n] " 1>&2
    read -r yes
    case "$yes" in
      y|Y|"") yes=true ;;
      n|N)    fail     ;;
      *)      yes=     ;;
    esac
  done
}

# Download the specified file.
#
download () # <url> [<out-file>]
{
  if test -n "$2"; then
    run curl -fL --connect-timeout "$cto" --max-time "$to" --progress-bar -o "$2" "$1"
  else
    run curl -fL --connect-timeout "$cto" --max-time "$to" --progress-bar -O "$1"
  fi
}

# Figure out if we need to bootstrap or if we can use the fast path. We consider
# the environment ready if both Wine and MSVC are present, and MSBuild is
# available in the expected location.
#
check_env ()
{
  if test "$force" = true; then
    return 1
  fi

  if ! test -d "$wn_dir" || ! test -d "$mi_dir"; then
    return 1
  fi

  if ! test -f "$mi_dir/bin/x86/msbuild.exe"; then
    return 1
  fi

  return 0
}

sys_deps ()
{
  if test -z "$deps"; then
    return
  fi

  diag "info: detecting package manager"

  # Probe the system for known package managers.
  #
  pm=
  if   command -v dnf >/dev/null 2>&1; then pm=dnf
  elif command -v yum >/dev/null 2>&1; then pm=yum
  elif command -v apt >/dev/null 2>&1; then pm=apt
  elif command -v pacman >/dev/null 2>&1; then pm=pacman
  fi

  if test -z "$pm"; then
    error "unable to detect package manager (dnf, yum, apt, pacman)"
  fi

  diag "info: using package manager $pm"

  case "$pm" in
    dnf|yum)
      cmd="sudo $pm install -y"
      pkgs="wine python3 msitools ca-certificates samba-winbind git curl gcc gcc-c++ make"
      ;;
    apt)
      cmd="sudo apt install -y"
      pkgs="wine python3 msitools ca-certificates winbind git curl build-essential"
      ;;
    pacman)
      cmd="sudo pacman -S --noconfirm"
      pkgs="wine python msitools ca-certificates samba git curl base-devel"
      ;;
  esac

  diag "info: installing system dependencies"

  # Deliberate unquoted expansion for command word splitting.
  #
  # shellcheck disable=SC2086
  run $cmd $pkgs
}

wine_setup ()
{
  diag "info: setting up wine environment"

  export WINEPREFIX="$wn_dir"
  export WINEDLLOVERRIDES="mscoree,mshtml="

  if ! test -d "$wn_dir"; then
    diag "info: initializing wine prefix at $wn_dir/"
    run wineboot --init
  fi

  mmsi="wine-mono-$mn_ver-x86.msi"
  murl="$mn_url/$mn_ver/$mmsi"

  run mkdir -p "$cc_dir"
  run chmod 700 "$cc_dir"

  mmsi_path="$cc_dir/$mmsi"

  if ! test -f "$mmsi_path" || ! test -O "$mmsi_path"; then
    diag "info: downloading wine-mono $mn_ver"

    # Download to a private temporary file first so an interrupted download is
    # never mistaken for a cached installer.
    #
    mmsi_tmp="$(mktemp "$mmsi_path.XXXXXX")" || fail
    download "$murl" "$mmsi_tmp"
    run mv -f "$mmsi_tmp" "$mmsi_path"
  else
    diag "info: using cached wine-mono installer"
  fi

  diag "info: installing wine-mono"
  run msiexec /i "$mmsi_path" /quiet
}

msvc_setup ()
{
  diag "info: setting up msvc toolchain"

  if ! test -d "msvc-wine"; then
    run git clone "$mw_url" msvc-wine
  else
    # We suppress the directory change warning here because our run wrapper
    # already guarantees that the script fails if the cd command returns a
    # non-zero exit status.
    #
    # shellcheck disable=SC2164
    run cd msvc-wine
    run git pull
    # shellcheck disable=SC2164
    run cd "$owd"
  fi

  # shellcheck disable=SC2164
  run cd msvc-wine

  # We use vsdownload.py to acquire the toolchain components directly from
  # Microsoft's servers, caching them to avoid redownloads.
  #
  if ! test -d "$mi_dir"; then
    diag "info: downloading msvc toolchain to $ca_dir/"
    run mkdir -p "$ca_dir"
    run python3 ./vsdownload.py --accept-license --cache "$ca_dir" --dest "$mi_dir"
  else
    diag "info: msvc toolchain already present at $mi_dir/"
  fi

  diag "info: installing msvc into wine prefix"
  run ./install.sh "$mi_dir"

  # shellcheck disable=SC2164
  run cd "$owd"
}

# Load the local Sentry configuration, if there is one. The file is not
# tracked by git since it carries the DSN of the project crash reports
# are submitted to. See sentry.bash.example for the expected contents.
#
sentry_setup ()
{
  if test "$no_se" = true; then
    if test "$se_up" = true; then
      error "--sentry-upload cannot be combined with --no-sentry"
    fi

    se_dsn=
    se_txt="disabled (--no-sentry)"
    return
  fi

  se_txt="disabled"

  if test -n "$se_dsn"; then
    se_txt="enabled (--sentry-dsn)"
    return
  fi

  if test "$se_set" = true && ! test -f "$se_file"; then
    error "sentry configuration file '$se_file' does not exist"
  fi

  if test -f "$se_file"; then
    diag "info: loading sentry configuration from $se_file"

    # Make sure the file is sourced from the current directory when it
    # is given as a bare name.
    #
    case "$se_file" in
      /*|./*|../*) sf="$se_file"   ;;
      *)           sf="./$se_file" ;;
    esac

    # Export everything the file sets so that sentry-cli and friends can
    # pick the configuration up from the environment as well.
    #
    set -a
    # shellcheck disable=SC1090
    . "$sf"
    set +a

    se_txt="enabled ($se_file)"
  else
    se_txt="enabled (environment)"
  fi

  se_dsn="$SENTRY_DSN"

  if test -z "$se_dsn"; then
    se_txt="disabled"
    diag "info: no sentry dsn configured, crash reporting will be compiled out"
    diag "  info: run 'cp sentry.bash.example $se_file' and fill in the dsn to enable it"
  fi
}

# Check that we can upload the debug symbols before we spend time building.
#
# Note that this is done after sentry_setup() since the configuration file
# may set the token.
#
sentry_upload_setup ()
{
  if test "$se_up" != true; then
    return
  fi

  check_cmd sentry-cli "see https://docs.sentry.io/cli/installation/"

  if test -z "${SENTRY_AUTH_TOKEN-}"; then
    diag "error: no sentry auth token to upload debug symbols with"
    diag "  info: set SENTRY_AUTH_TOKEN in $se_file or in the environment"
    fail
  fi
}

# Upload the debug symbols of the build, along with the sources they refer to,
# so that Sentry can symbolicate its reports and show the code around each
# frame.
#
# The PDBs refer to the sources by their path under Wine (Z:\home\...), which
# sentry-cli can't open since it runs natively. However, a path that doesn't
# start with / is relative to the current directory and, on Linux, a backslash
# is just another character in a file name. So we create a directory with an
# entry named after each such path, linking to the actual file, and run
# sentry-cli from there.
#
upload_symbols ()
{
  diag "info: uploading debug symbols to sentry"

  bd="$owd/build/bin/x64/$cfg"
  sd="$(mktemp -d)"

  if test -z "$sd"; then
    error "unable to create temporary directory"
  fi

  # Map each Z: path (the root of the Linux filesystem under Wine) back to
  # the file it refers to. We skip what doesn't exist here, such as the
  # sources of the CRT (which refer to Microsoft's build machines).
  #
  # Note that we only look at the PDBs of the modules: the others belong to
  # static libraries, whose code is in the PDB of the module they are linked
  # into.
  #
  for m in "$bd"/*.dll "$bd"/*.exe; do
    p="${m%.*}.pdb"

    if test -f "$p"; then
      sentry-cli debug-files print-sources "$p"
    fi
  done | sed -n 's/^  \([Zz]:\\.*\)$/\1/p' | sort -u |
  while IFS= read -r w; do
    # shellcheck disable=SC1003
    f="/$(printf '%s' "$w" | cut -c4- | tr '\\' '/')"

    if test -f "$f" && ! test -e "$sd/$w"; then
      ln -s "$f" "$sd/$w"
    fi
  done

  # shellcheck disable=SC2164
  run cd "$sd"
  run sentry-cli debug-files upload --include-sources "$bd"

  # shellcheck disable=SC2164
  run cd "$owd"
  run rm -rf "$sd"
}

gen_info ()
{
  diag "info: generating build information"

  rev="$(git rev-list --count HEAD 2>/dev/null | tr -d '\n')"
  br="$(git branch --show-current 2>/dev/null | tr -d '\n')"

  # Try to extract the current git branch name. First we attempt the modern
  # --show-current. If that fails (for example, on older git versions), we
  # fallback to parsing the decoration from git show.
  #
  # If you are unfamiliar with sed, this substitution might look cryptic. Let's
  # break down exactly what 's/.*,.*, \([^)]*\).*/\1/p' does:
  #
  # 1. By default, sed prints every line it reads to the screen whether it
  #    matched a search pattern or not. The '-n' flag tells it to stay quiet and
  #    suppress this default output.
  #
  # 2. 's/FIND/REPLACE/p' tells sed to search, replace, and then print ('p')
  #    only if the substitution is successful.
  #
  # 3. In the FIND pattern, '.*,.*, ' uses the greedy '.*' to consume everything
  #    up to a comma, then another comma, followed by a space. This skips past
  #    the initial branch decorations.
  #
  # 4. '\(' and '\)' create a capture group. Inside it, '[^)]*' means "match any
  #    sequence of characters as long as they are not a closing bracket".
  #
  # 5. The final '.*' simply consumes the rest of the line.
  #
  # 6. Finally, the '\1' in the REPLACE section tells sed to replace the entire
  #    matched line with whatever text was caught inside our first capture
  #    group.
  #
  if test -z "$br"; then
    br="$(git show -s --pretty=%d HEAD 2>/dev/null | sed -n 's/.*,.*, \([^)]*\).*/\1/p' | tr -d '\n')"
  fi

  if test -z "$br"; then
    br="develop"
  fi

  over="(none)"
  if test -f "src/version.hpp"; then
    over="$(grep "#define REVISION " src/version.hpp 2>/dev/null | awk '{print $3}' | tr -d '\n')"
    if test -z "$over"; then
      over="(none)"
    fi
  fi

  if test "$over" = "$rev"; then
    diag "info: version information is up to date"
    return
  fi

  diag "info: updating version $over -> $rev ($br)"

  # Note that Resource.rc includes this header as well and so it must only
  # contain comments and preprocessor directives (see premake/revision.lua).
  #
  cat > src/version.hpp << EOF
/* Automatically generated by bootstrap script. Do not touch! */
#define GIT_BRANCH "$br"
#define REVISION $rev
#define REVISION_STR "r$rev"
EOF

  if test "$br" = "develop"; then
    echo "#define EXPERIMENTAL_BUILD" >> src/version.hpp
  fi
}

# Generate the VSCode configuration so IntelliSense works out of the box.
#
# Note that we need to figure out the exact versions of msvc and the Windows SDK
# installed in the prefix. If multiple versions are present, we pick the latest
# one by sorting the directory names as versions.
#
gen_vscode ()
{
  diag "info: generating vscode configuration"

  run mkdir -p .vscode

  mv="14.44.35207"
  sv="10.0.26100.0"

  # We rely on GNU sort -V to correctly order the semantic version directories.
  #
  # Also it's safe to use ls here because MSVC version folders are guaranteed to
  # only contain alphanumeric characters and dots.
  #
  if test -d "$mi_dir/vc/tools/msvc"; then
    # shellcheck disable=SC2012
    v="$(ls "$mi_dir/vc/tools/msvc" | sort -V | tail -n 1)"
    if test -n "$v"; then mv="$v"; fi
  fi

  if test -d "$mi_dir/kits/10/Include"; then
    # shellcheck disable=SC2010,SC2012
    v="$(ls "$mi_dir/kits/10/Include" | grep -E '^10\.' | sort -V | tail -n 1)"
    if test -n "$v"; then sv="$v"; fi
  fi

  cat > .vscode/c_cpp_properties.json << EOF
{
  "configurations":[
    {
      "name": "Linux",
      "includePath":[
        "\${default}",
        "$mi_dir/vc/tools/msvc/$mv/atlmfc/include",
        "$mi_dir/vc/tools/msvc/$mv/include",
        "$mi_dir/kits/10/Include/$sv/shared",
        "$mi_dir/kits/10/Include/$sv/ucrt",
        "$mi_dir/kits/10/Include/$sv/um",
        "$mi_dir/kits/10/Include/$sv/winrt",
        "\${workspaceFolder}/**"
      ],
      "defines":[],
      "cStandard": "c23",
      "cppStandard": "c++23",
      "intelliSenseMode": "windows-msvc-x64",
      "forcedInclude":[
        "$owd/src/STDInclude.hpp"
      ]
    }
  ],
  "version": 4
}
EOF
}

gen_bbuild ()
{
  diag "info: generating build files"

  if ! test -f "tools/premake5.exe"; then
    error "premake5 executable not found in tools/ directory"
  fi

  # The build information is generated by gen_info() since the build can't
  # run git under Wine.
  #
  pargs="--no-buildinfo"
  if test -n "$se_dsn"; then
    pargs="$pargs --sentry-dsn=$se_dsn"
  fi
  if test "$prof" = true; then
    pargs="$pargs --profile"
  fi

  # Deliberate unquoted expansion for premake argument word splitting.
  #
  # shellcheck disable=SC2086
  run wine tools/premake5.exe $pargs vs2026
}

compile ()
{
  diag "info: building IW4x client ($cfg)"

  sln="build/iw4x.slnx"
  if ! test -f "$sln"; then
    error "solution file $sln not found"
  fi

  args="/p:Configuration=$cfg /p:Platform=x64"
  if test "$verb" = true; then
    args="$args /verbosity:detailed"
  fi

  # Deliberate unquoted expansion for msbuild argument word splitting.
  #
  # shellcheck disable=SC2086
  run "$mi_dir/bin/x86/msbuild.exe" "$sln" $args
}

build ()
{
  diag
  diag "-------------------------------------------------------------------------"
  diag
  diag "About to perform fast path build of IW4x client."
  diag
  diag "Build configuration: $cfg"
  diag "Wine prefix:         $wn_dir/"
  diag "MSVC install dir:    $mi_dir/"
  diag "Crash reporting:     $se_txt"
  diag "Profiling:           $(if test "$prof" = true; then echo enabled; else echo disabled; fi)"
  diag
  diag "To perform a from-scratch bootstrap, specify the --force option."
  diag
  prompt

  if test -n "$submods"; then
    diag "info: updating git submodules"
    update_submodules
  fi

  gen_info
  gen_vscode
  gen_bbuild
  compile

  if test "$se_up" = true; then
    upload_symbols
  fi

  diag
  diag "-------------------------------------------------------------------------"
  diag
  diag "Build configuration: $cfg"
  diag "Output directory:    $owd/build/"
  diag
}

bootstrap ()
{
  diag
  diag "-------------------------------------------------------------------------"
  diag
  diag "About to bootstrap IW4x build environment and compile client."
  diag
  diag "Build configuration: $cfg"
  diag "Wine prefix:         $wn_dir/"
  diag "MSVC install dir:    $mi_dir/"
  diag "Crash reporting:     $se_txt"
  diag "Profiling:           $(if test "$prof" = true; then echo enabled; else echo disabled; fi)"
  diag
  if test "$clean" = true; then
  diag "WARNING: --clean option will remove existing wine and msvc installations."
  diag
  fi
  prompt

  if test "$clean" = true; then
    diag "info: cleaning build environment"
    run rm -rf build/ msvc-wine/ "$wn_dir" "$mi_dir" "$cc_dir"/wine-mono-*.msi
  fi

  sys_deps

  check_cmd wine "install wine package for your distribution"
  check_cmd git "install git package for your distribution"
  check_cmd curl "install curl package for your distribution"
  check_cmd python3 "install python3 package for your distribution"
  check_cmd msiexec "wine installation may be incomplete"

  wine_setup
  msvc_setup

  if test -n "$submods"; then
    diag "info: updating git submodules"
    update_submodules
  fi

  gen_info
  gen_vscode
  gen_bbuild
  compile

  if test "$se_up" = true; then
    upload_symbols
  fi

  diag
  diag "-------------------------------------------------------------------------"
  diag
  diag "Build configuration: $cfg"
  diag "Output directory:    $owd/build/"
  diag
  diag "To rebuild, change to $owd/ and run:"
  diag
  diag "  sh $prog $(echo "$cfg" | tr '[:upper:]' '[:lower:]')"
  diag
}

main ()
{
  sentry_setup
  sentry_upload_setup

  if check_env; then
    build
  else
    bootstrap
  fi
}

main
