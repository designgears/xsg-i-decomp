set -e
d=$1; out=$2
cd /srv/projects/xsg-i-decomp/.work/src; rm -rf b-$d; mkdir b-$d; cd b-$d
F="-O2 -std=gnu89 -fcommon -w"
CC="gcc -m32" CFLAGS="$F" ../$d/configure --host=i686-linux-gnu --build=i686-linux-gnu --target=ee --disable-nls --disable-shared > cfg.log 2>&1
make -j16 all-gas MAKEINFO=true CC="gcc -m32" CFLAGS="$F" > mk.log 2>&1 || make all-gas MAKEINFO=true CC="gcc -m32" CFLAGS="$F" >> mk.log 2>&1
mkdir -p $out; cp gas/as-new $out/ee-as; echo OK $d
