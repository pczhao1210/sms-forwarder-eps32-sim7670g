#pragma once
#include <cassert>
#include <cerrno>
#include <sys/stat.h>
#include "SPIFFS.h"

inline bool failSpiffsStat = false;
inline int fakeSpiffsStat(const char* path, struct stat* st) {
  if (failSpiffsStat) { errno = EIO; return -1; }
  std::string name(path);
  assert(name.rfind("/spiffs/", 0) == 0);
  auto entry = SPIFFS.files.find(name.substr(7));
  if (entry == SPIFFS.files.end()) { errno = ENOENT; return -1; }
  st->st_size = entry->second->size();
  return 0;
}
#define stat(path, st) fakeSpiffsStat(path, st)
