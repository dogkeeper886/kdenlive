#!/bin/bash
# Build this Kdenlive source on Rocky Linux 9, without Flatpak or a container.
#   build.sh packages     install the compiler, Qt and other packages (sudo, once per PC)
#   build.sh libs         build the libraries Rocky 9 lacks or has too old; skips finished ones
#   build.sh app          build and install Kdenlive
#   build.sh test         build and run Kdenlive's own tests
#   build.sh run [FILE]   start the build with its own settings
# Everything but the packages goes into $KDENLIVE_LOCAL (default ~/kdenlive-local).
set -eo pipefail

SRC=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
OUT=${KDENLIVE_LOCAL:-$HOME/kdenlive-local}
P=$OUT/prefix
JOBS=${JOBS:-$(($(nproc) > 2 ? $(nproc) - 2 : 1))}
KF=6.30.0
MLT=7.42.0

PACKAGES="gcc-toolset-14-gcc-c++ cmake ninja-build bison flex gperf gettext-devel swig
qt6-qtbase-devel qt6-qtbase-private-devel qt6-qtdeclarative-devel qt6-qtsvg-devel qt6-qtmultimedia-devel
qt6-qtnetworkauth-devel qt6-qttools-devel qt6-qtshadertools-devel qt6-qtimageformats qt6-qtwayland-devel
qt6-qt5compat-devel qt6-qtspeech-devel
ffmpeg-devel frei0r-plugins frei0r-devel rubberband-devel sox-devel fftw-devel libsamplerate-devel
libebur128-devel ladspa-devel vid.stab-devel SDL2-devel alsa-lib-devel libvorbis-devel pulseaudio-libs-devel
rnnoise-devel opencv-devel libexif-devel imath-devel eigen3-devel
python3-lxml bzip2 libxml2-devel libxslt-devel docbook-style-xsl docbook-dtds perl-URI libarchive-devel bzip2-devel xz-devel
libzstd-devel libcanberra-devel lmdb-devel libmount-devel libblkid-devel libacl-devel libattr-devel polkit-devel
openssl-devel giflib-devel libmtp-devel systemd-devel NetworkManager-libnm-devel qrencode-devel
libxkbcommon-devel xcb-util-keysyms-devel xcb-util-wm-devel libXfixes-devel libXcursor-devel libSM-devel
mesa-libGL-devel wayland-devel wayland-protocols-devel plasma-wayland-protocols breeze-icon-theme"

use_prefix() {
  set +e; source /opt/rh/gcc-toolset-14/enable; set -e
  export PATH=$P/bin:$PATH CMAKE_PREFIX_PATH=$P PKG_CONFIG_PATH=$P/lib64/pkgconfig:$P/lib/pkgconfig
  export LD_LIBRARY_PATH=$P/lib64:$P/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
  export XDG_DATA_DIRS=$P/share:/usr/local/share:/usr/share XDG_CONFIG_DIRS=$P/etc/xdg:/etc/xdg
  export QT_PLUGIN_PATH=$P/lib64/plugins QML_IMPORT_PATH=$P/lib64/qml QML2_IMPORT_PATH=$P/lib64/qml
}

# Keep test runs away from the user's own Kdenlive settings.
use_settings() {
  local d=$OUT/$1; mkdir -p "$d"/{config,cache,data,state}
  export XDG_CONFIG_HOME=$d/config XDG_CACHE_HOME=$d/cache XDG_DATA_HOME=$d/data XDG_STATE_HOME=$d/state
}

# One line per library, in build order: name|source|cmake options
libraries() {
  local common="-DCMAKE_INSTALL_PREFIX=$P -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=OFF -DPython_EXECUTABLE=/usr/bin/python3 -DPython3_EXECUTABLE=/usr/bin/python3"
  local kde="$common -DBUILD_QCH=OFF -DBUILD_PYTHON_BINDINGS=OFF -DBUILD_DESIGNERPLUGIN=OFF" lib
  for lib in extra-cmake-modules karchive kcodecs kconfig kcoreaddons ki18n kwidgetsaddons kitemviews \
    "kguiaddons -DWITH_WAYLAND=OFF" "kwindowsystem -DKWINDOWSYSTEM_WAYLAND=OFF" solid \
    "sonnet -DSONNET_NO_BACKENDS=ON" breeze-icons attica kdbusaddons kcolorscheme kauth kcrash kcompletion \
    kglobalaccel knotifications kpackage kiconthemes kconfigwidgets kjobwidgets kservice ktextwidgets kxmlgui \
    kbookmarks "kio -DWITH_WAYLAND=OFF" knotifyconfig syndication kirigami knewstuff kfilemetadata kcmutils \
    kitemmodels "prison -DWITH_DMTX=OFF -DWITH_ZXING=OFF -DWITH_MULTIMEDIA=OFF" purpose qqc2-desktop-style; do
    set -- $lib
    echo "$1|https://github.com/KDE/$1/archive/refs/tags/v$KF.tar.gz|$kde ${*:2}"
  done
  echo "opentimelineio|https://github.com/AcademySoftwareFoundation/OpenTimelineIO.git@v0.18.1|$common -DOTIO_FIND_IMATH=ON -DOTIO_DEPENDENCIES_INSTALL=OFF"
  echo "kddockwidgets|https://github.com/KDAB/KDDockWidgets/releases/download/v2.4.0/kddockwidgets-2.4.0.tar.gz|$common -DKDDockWidgets_QT6=ON -DKDDockWidgets_FRONTENDS=qtwidgets"
  echo "mlt|https://github.com/mltframework/mlt.git@v$MLT|$common -DMOD_QT=OFF -DMOD_QT6=ON -DMOD_GLAXNIMATE=OFF -DMOD_GLAXNIMATE_QT6=ON -DMOD_OPENCV=OFF -DMOD_MOVIT=OFF -DMOD_PLACEBO=OFF -DMOD_RNNOISE=OFF -DUSE_LV2=OFF"
}

build_library() { # name source options
  local src=$OUT/src/$1 build=$OUT/build/$1
  rm -rf "$src" "$build"; mkdir -p "$src"
  case $2 in
    *.git@*) git clone -q --depth 1 --recurse-submodules --shallow-submodules -b "${2##*@}" "${2%@*}" "$src" ;;
    *) curl -fsSL --retry 3 "$2" | tar xz --strip-components=1 -C "$src" ;;
  esac && cmake -GNinja -S "$src" -B "$build" $3 && ninja -C "$build" -j"$JOBS" && ninja -C "$build" install
}

configure() { # ON or OFF: with Kdenlive's own tests or without
  cmake -GNinja -S "$SRC" -B "$OUT/build/kdenlive" -DCMAKE_INSTALL_PREFIX="$P" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DRELEASE_BUILD=OFF -DBUILD_TESTING="$1" -DKDE_INSTALL_USE_QT_SYS_PATHS=OFF
}

failed() { echo "FAILED $1, log: $2"; grep -E "CMake Error|error:|not found|^ \* .*(QMLModule|,)" "$2" | tail -15; exit 1; }

case $1 in
  packages)
    # Only these repositories: -y would also accept a new key from any other one.
    sudo dnf install -y --setopt=install_weak_deps=False --disablerepo='*' \
      --enablerepo=baseos,appstream,crb,extras,epel,rpmfusion-free-updates $PACKAGES ;;
  libs)
    use_prefix; mkdir -p "$OUT"/{src,build,logs,done}
    while IFS='|' read -r name source options; do
      recipe="$source $options"
      [ "$(cat "$OUT/done/$name" 2>/dev/null)" = "$recipe" ] && continue
      start=$SECONDS
      build_library "$name" "$source" "$options" >"$OUT/logs/$name.log" 2>&1 </dev/null || failed "$name" "$OUT/logs/$name.log"
      rm -rf "$OUT/src/$name" "$OUT/build/$name"
      echo "$recipe" >"$OUT/done/$name"; echo "ok $name $((SECONDS - start))s"
    done < <(libraries)
    echo "all libraries are ready" ;;
  app)
    use_prefix; mkdir -p "$OUT/logs"; log=$OUT/logs/kdenlive.log
    { configure OFF && ninja -C "$OUT/build/kdenlive" -j"$JOBS" && ninja -C "$OUT/build/kdenlive" install; } >"$log" 2>&1 || failed kdenlive "$log"
    echo "ok $(QT_QPA_PLATFORM=offscreen "$P/bin/kdenlive" --version), built from $SRC" ;;
  test)
    use_prefix; use_settings test-settings; export QT_QPA_PLATFORM=offscreen; mkdir -p "$OUT/logs"; log=$OUT/logs/tests-build.log
    { configure ON && ninja -C "$OUT/build/kdenlive" -j"$JOBS"; } >"$log" 2>&1 || failed tests "$log"
    ctest --test-dir "$OUT/build/kdenlive" --output-on-failure --timeout 300 >"$OUT/logs/tests.log" 2>&1 || true
    sed -n '/tests passed/,$p' "$OUT/logs/tests.log"; echo "log: $OUT/logs/tests.log" ;;
  run)
    use_prefix; use_settings run-settings; export QT_FORCE_STDERR_LOGGING=1
    exec "$P/bin/kdenlive" "${@:2}" ;;
  *)
    sed -n '2,8p' "$0"; exit 2 ;;
esac
