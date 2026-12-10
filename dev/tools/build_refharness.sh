#!/bin/sh
# build the VU1 reference harness outside port/build (a cmake reconfigure there can drop the xsg binary mid-run)
cd /srv/projects/xsg-i-decomp/port && gcc -m32 -std=gnu11 -O2 -g -msse2 -mfpmath=sse -ffp-contract=off -Wall -Wno-misleading-indentation \
  -D_FILE_OFFSET_BITS=64 tests/test_vu1_ref.c $(ls render/vu1_ref/vu1_*.c) -lm -o /srv/projects/xsg-i-decomp/.work/test_vu1_ref
