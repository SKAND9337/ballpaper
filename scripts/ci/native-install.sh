#!/usr/bin/env bash
set -euo pipefail
[[ -f /.dockerenv && $EUID == 0 ]] || { echo 'Run native.sh, not this script on the host.' >&2; exit 1; }
format=${1:?}
case "$format" in
    deb)
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        apt-get install -y --no-install-recommends /packages/ballpaper_*.deb
        dpkg --verify ballpaper
        ;;
    rpm)
        dnf install -y --setopt=install_weak_deps=False /packages/ballpaper-*.rpm
        rpm --verify ballpaper
        ;;
    arch)
        sed -i 's@usr/share/doc/\*@@g' /etc/pacman.conf
        pacman -Syu --noconfirm
        pacman -U --noconfirm /packages/ballpaper-*.pkg.tar.zst
        pacman -Qkk ballpaper
        ;;
    *) exit 1 ;;
esac
for executable in ballpaper ballpaperd ballpaperctl ballpaper-helper; do
    libraries=$(ldd "/usr/bin/$executable")
    printf '%s\n' "$libraries"
    if grep -F 'not found' <<< "$libraries"; then exit 1; fi
done
for executable in ballpaper ballpaperd ballpaperctl papers papersd papersctl; do "$executable" --help > /dev/null; done
test -s /usr/share/applications/ballpaper.desktop
test -s /usr/share/ballpaper/assets/fonts/noctalia-tabler.ttf
test -s /usr/share/ballpaper/transitions/studio/environment.rgba
test -s /usr/share/licenses/ballpaper/LICENSE
case "$format" in
    deb) apt-get install -y --no-install-recommends python3 sway grim wtype libgl1-mesa-dri fonts-dejavu-core desktop-file-utils ;;
    rpm) dnf install -y python3 sway grim wtype mesa-dri-drivers dejavu-sans-fonts desktop-file-utils shadow-utils ;;
    arch) pacman -S --noconfirm --needed python sway grim wtype mesa ttf-dejavu desktop-file-utils ;;
esac
desktop-file-validate /usr/share/applications/ballpaper.desktop
useradd --create-home smoke
mkdir -p /output/smoke
chown smoke:smoke /output/smoke
runuser -u smoke -- env BALLPAPER_TEST_BIN=/usr/bin python3 /source/tests/native_package.py /output/smoke
