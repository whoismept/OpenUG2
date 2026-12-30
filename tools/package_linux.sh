#!/usr/bin/env bash
# Ubuntu 22.04+ x86_64 or arm64 bundle; runtime libraries remain system packages.
set -euo pipefail
[[ $(uname -s) == Linux ]] || { echo 'Package this target on Linux.' >&2; exit 1; }
case $(uname -m) in
    x86_64) arch=x86_64 machine=3e00 ;;
    aarch64) arch=arm64 machine=b700 ;;
    *) echo "No Linux package for $(uname -m)." >&2; exit 1 ;;
esac
[[ $(od -An -tx1 -j18 -N2 nfsu2 | tr -d ' ') == "$machine" ]] || { echo "nfsu2 is not an $arch program." >&2; exit 1; }
name=OpenUG2-linux-$arch
root=build/$name
mkdir -p build
mkdir "$root"
cp nfsu2 "$root/openug2"
[[ ! -f nfsu2-vk ]] || cp nfsu2-vk "$root/openug2-vk"
[[ ! -f build/rhi_vk_smoke ]] || cp build/rhi_vk_smoke "$root/"
mkdir "$root/licenses"
cp LICENSE "$root/licenses/OpenUG2.txt"
cp third_party/imgui/LICENSE.txt "$root/licenses/ImGui.txt"
cp docs/TEST_BUILDS.md "$root/README.md"
printf 'version=%s\nrevision=%s\nvariant=OpenGL DebugUI\narchitecture=%s\n%s\n' \
    "${OPENUG2_VERSION:-development}" "$(git rev-parse HEAD)" "$arch" "$(getconf GNU_LIBC_VERSION)" > "$root/BUILD.txt"
ldd nfsu2 > "$root/RUNTIME-LIBRARIES.txt"
if grep -q 'not found' "$root/RUNTIME-LIBRARIES.txt"; then
    echo 'A required runtime library is missing.' >&2; exit 1
fi
tar -czf "build/$name.tar.gz" -C build "$name"
echo "Linux package: build/$name.tar.gz"
