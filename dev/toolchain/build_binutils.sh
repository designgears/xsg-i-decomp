set -ex
T=/srv/projects/xsg-i-decomp/.work/toolchains
cd /srv/projects/xsg-i-decomp/.work/src
[ -d bg ] || git clone -q --filter=blob:none --no-checkout https://github.com/ps2dev/binutils-gdb.git bg
cd bg; git fetch -q origin 616e51fa6ed9d1e8f4bda7d0087fac30c5398aa9 3eb45ea37f0efd498d1de3cf9562de07197aefa8
git worktree add -f ../ee 616e51fa6ed9d1e8f4bda7d0087fac30c5398aa9 || true
git worktree add -f ../dvp 3eb45ea37f0efd498d1de3cf9562de07197aefa8 || true
cd ..; mkdir -p b-ee b-dvp
( cd b-ee && ../ee/configure --prefix=$T/ee-binutils --target=mips64r5900el-ps2-elf --disable-separate-code --disable-sim --disable-gdb --disable-gdbserver --disable-nls --disable-werror --without-debuginfod --with-python=no >/dev/null && make -j16 MAKEINFO=true all-gas all-ld all-binutils >/dev/null && make MAKEINFO=true install-gas install-ld install-binutils >/dev/null ) &
( cd b-dvp && ../dvp/configure --target=dvp --disable-nls --disable-werror --disable-gdb --disable-gdbserver --disable-gprofng --disable-sim --disable-gprof --disable-gold --without-debuginfod --without-zstd --without-zlib --disable-shared >/dev/null && make -j16 MAKEINFO=true all-gas >/dev/null && mkdir -p $T/dvp-binutils-3eb45ea/bin && cp gas/as-new $T/dvp-binutils-3eb45ea/bin/dvp-as ) &
wait; echo BINUTILS_DONE
