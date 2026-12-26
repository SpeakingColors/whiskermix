#!/bin/bash
# Builds the Flatpak: bash packaging/flatpak/build.sh OUT.flatpak   (Ubuntu; used by release.yml and flatpak.yml)
set -ex
out=$(realpath -m "$1"); cd "$(dirname "$0")/../.."
hub=https://dl.flathub.org/repo/flathub.flatpakrepo; id=io.github.speakingcolors.WhiskerMix
again() { for n in 1 2 3; do timeout "$1" "${@:2}" && return 0; echo "try $n failed or stalled: ${*:2:3}"; done; return 1; }   # downloads sometimes stall
sudo apt-get update -q; sudo apt-get install -yq flatpak flatpak-builder
again 60 flatpak remote-add --user --if-not-exists flathub $hub
again 1500 flatpak-builder --user --force-clean --install-deps-from=flathub --repo=repo build-dir packaging/flatpak/$id.yml
test -f build-dir/files/bin/WhiskerMix
mkdir -p "$(dirname "$out")"
# --runtime-repo: the file itself says where the shared Freedesktop package comes from, so a computer without Flathub can fetch it
flatpak build-bundle --runtime-repo=$hub repo "$out" $id
ls -l "$out"
