set -x
S=/srv/projects/xsg-i-decomp/.work/src; T=/srv/projects/xsg-i-decomp/.work/toolchains
P=$T/iop-gcc2.8.1-20261023; F="-O2 -std=gnu89 -fcommon -w"
cd $S
( rm -rf b-iopbu && mkdir b-iopbu && cd b-iopbu && CC="gcc -m32" CFLAGS="$F" ../eetc/iop/binutils-2.9.1/configure --target=mipsel-scei-elfl --host=i686-linux-gnu --build=i686-linux-gnu --prefix=$P --disable-nls > cfg.log 2>&1 && make -j16 MAKEINFO=true CFLAGS="$F" > mk.log 2>&1 && make MAKEINFO=true install > in.log 2>&1; echo BU=$? ) &
( rm -rf b-iopld && mkdir b-iopld && cd b-iopld && ../ee/configure --target=mipsel-none-elf --prefix=$T/iop-binutils-20261023 --disable-nls --disable-werror --disable-gdb --disable-gdbserver --disable-sim --without-debuginfod --with-python=no > cfg.log 2>&1 && make -j16 MAKEINFO=true all-ld > mk.log 2>&1 && make MAKEINFO=true install-ld > in.log 2>&1; echo LD=$? ) &
wait
