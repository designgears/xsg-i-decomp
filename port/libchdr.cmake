# libchdr (BSD-3, MAME's CHD reader, its decompressors bundled): CHD disc images (#7).
# Fetched at a pinned commit and built as one translation unit (its unity.c), not through its
# own CMake, so the game (-m32) and xsg-gpu (native) each compile it with their own flags.
include(FetchContent)
set(XSG_LIBCHDR_COMMIT 72db197125ab29f1ef3bec4066884ec0e10851c8 CACHE STRING "libchdr commit")
FetchContent_Declare(libchdr
  GIT_REPOSITORY https://github.com/rtissera/libchdr
  GIT_TAG ${XSG_LIBCHDR_COMMIT}
  GIT_PROGRESS FALSE)
FetchContent_GetProperties(libchdr)
if(NOT libchdr_POPULATED)
  FetchContent_Populate(libchdr)
endif()
set(XSG_LIBCHDR_UNITY "${libchdr_SOURCE_DIR}/unity.c")
set(XSG_LIBCHDR_INCS "${libchdr_SOURCE_DIR}/include" "${libchdr_SOURCE_DIR}/deps/lzma-26.02/include"
    "${libchdr_SOURCE_DIR}/deps/zstd-1.6.0" "${libchdr_SOURCE_DIR}/deps/miniz-3.1.2")   # miniz: CSO's deflate (xsg_image.c)
# _FILE_OFFSET_BITS: libchdr_chd.c sets it itself, but in the unity build the decompressors include the
# system headers first, and a 32-bit fopen then fails on an image over 4 GB.
# MINIZ_DEFLATE_APIS: its PNG writer too, for a mod's full-size pictures (mods_models.c).
set(XSG_LIBCHDR_DEFS WANT_RAW_DATA_SECTOR=0 WANT_SUBCODE=0 VERIFY_BLOCK_CRC=1 _FILE_OFFSET_BITS=64 MINIZ_DEFLATE_APIS)
