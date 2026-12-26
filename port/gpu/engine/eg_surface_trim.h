/* eg_surface_trim.cpp: the enhanced textures' cache folder kept under [renderer] texture_cache.  TrimStart: once, with the folder; Stored: a
   file of these bytes was written; Used: one was read (its time says so).  Cap: the limit in bytes; CacheBytes: what the folder holds, 0 until
   it was counted. */
#ifndef XSG_EG_SURFACE_TRIM_H
#define XSG_EG_SURFACE_TRIM_H

#include <cstdint>
#include <string>

namespace eg::surface {

void Behind();      // this thread only gets the processor when nothing else wants it
void TrimStart(const std::string& dir);
void Stored(uint64_t bytes);
void Used(const std::string& path);
uint64_t Cap();
uint64_t CacheBytes();

}  // namespace eg::surface

#endif
