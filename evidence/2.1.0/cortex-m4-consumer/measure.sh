#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
d=$PWD
export PATH="$d/arm/usr/bin:$PATH"
gcc=arm-none-eabi-gcc
crt="$d/arm/usr/lib/arm-none-eabi/newlib/thumb/v7e-m/nofp"
inc="-isystem $d/arm/usr/include/newlib"
arch=(-mcpu=cortex-m4 -mthumb -mfloat-abi=soft)
export CMAKE_BUILD_PARALLEL_LEVEL=2
for version in pre current; do
    case "$version" in
        pre) sha=d1da8915f63b955d01fbc46150fcabcf1cf8ac9a; tree=8c32a7c12b8c7a23456e6b799ea0df29908fbfd4 ;;
        current) sha=f74779ccee4aada01e7b74e91ede6dcbad031cb5; tree=3b3151ed7df2b0fd3586b40c976d34516e95158c ;;
    esac
    if [ ! -d "$version" ]; then git -C repo worktree add --quiet --detach "$d/$version" "$sha"; fi
    test "$(git -C "$version" rev-parse HEAD)" = "$sha"
    test "$(git -C "$version" rev-parse HEAD^{tree})" = "$tree"
    test -z "$(git -C "$version" status --porcelain)"
    for feature in OFF ON; do
        b="$version-$feature"
        cmake -S "$version" -B "$b" \
            --toolchain "$d/$version/cmake/toolchains/arm-none-eabi.cmake" \
            -DCMAKE_BUILD_TYPE=MinSizeRel -DCF_BUILD_TESTING=OFF \
            -DCF_BUILD_EXAMPLES=OFF -DCF_BUILD_TOOLS=OFF -DCF_ENABLE_GATES=OFF \
            -DCF_PROFILE=default -DCF_WITH_TOML="$feature" \
            "-DCMAKE_C_FLAGS=${arch[*]} -ffunction-sections -fdata-sections $inc" \
            -DCMAKE_INSTALL_PREFIX="$d/pkg-$b" > "$b.configure.log" 2>&1
        cmake --build "$b" --target configforge > "$b.build.log" 2>&1
        flag=0; if [ "$feature" = ON ]; then flag=1; fi
        "$gcc" "${arch[@]}" -std=c89 -pedantic-errors -Wall -Wextra -Werror -Os \
            -ffunction-sections -fdata-sections -DPROBE_TOML=$flag \
            -I "$b/staged/include" \
            -isystem "$d/arm/usr/include/newlib" "-B$crt/" "-L$crt" \
            --specs="$crt/nosys.specs" -Wl,--gc-sections "-Wl,-Map,$b.map" \
            probe.c "$b/libconfigforge.a" -lm -o "$b.elf" > "$b.link.log" 2>&1
        arm-none-eabi-objcopy -O binary "$b.elf" "$b.bin"
        arm-none-eabi-readelf -lW "$b.elf" > "$b.segments"
        arm-none-eabi-size "$b.elf"
        wc -c "$b.bin"
        arm-none-eabi-nm "$b.elf" > "$b.symbols"
        if [ "$feature" = ON ]; then
            grep -E 'toml' "$b.symbols" | head -5
        fi
        test -z "$(git -C "$version" status --porcelain)"
    done
done
sha256sum probe.c measure.sh
