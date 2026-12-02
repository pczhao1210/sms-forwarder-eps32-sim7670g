#pragma once

#include <ArduinoJson.h>
#include <initializer_list>
#include "verified_file.h"

enum class JsonFileState { Valid, Missing, Invalid, Unavailable };

template <typename Validate>
JsonFileState readJsonFile(const char* path, DynamicJsonDocument& doc, Validate valid) {
  bool exists;
  size_t size;
  if (!probeSpiffsFile(path, exists, size)) return JsonFileState::Unavailable;
  if (!exists) return JsonFileState::Missing;
  File file = SPIFFS.open(path, "r");
  if (!file || file.size() != size || !doc.capacity()) return JsonFileState::Unavailable;
  CheckedJsonReader reader{file, size};
  DeserializationError error = deserializeJson(doc, reader);
  if (reader.failed || error == DeserializationError::NoMemory || doc.overflowed()) return JsonFileState::Unavailable;
  if (error || !valid(doc)) return JsonFileState::Invalid;
  for (int c; (c = reader.read()) >= 0;) {
    if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return JsonFileState::Invalid;
  }
  return reader.failed ? JsonFileState::Unavailable : JsonFileState::Valid;
}

// Prefer the newest authoritative file. Only a *proven* missing/invalid
// candidate permits trying an older one. Never overwrite the recovery source.
template <typename Validate>
JsonFileState recoverJsonFile(const char* primary, const char* backup, const char* temp, const char* quarantine,
                              DynamicJsonDocument& doc, Validate valid) {
  JsonFileState initial = readJsonFile(primary, doc, valid);
  if (initial == JsonFileState::Valid || initial == JsonFileState::Unavailable) return initial;
  bool found = initial != JsonFileState::Missing;
  for (const char* path : {backup, temp, quarantine}) {
    JsonFileState state = readJsonFile(path, doc, valid);
    if (state == JsonFileState::Unavailable) return state;
    if (state == JsonFileState::Missing) continue;
    found = true;
    if (state != JsonFileState::Valid) continue;
    if (initial == JsonFileState::Invalid) {
      bool quarantined;
      size_t ignored;
      if (!probeSpiffsFile(quarantine, quarantined, ignored)) return JsonFileState::Unavailable;
      bool cleared = quarantined ? SPIFFS.remove(primary) : SPIFFS.rename(primary, quarantine);
      if (!cleared) return JsonFileState::Unavailable;
    }
    return SPIFFS.rename(path, primary) ? JsonFileState::Valid : JsonFileState::Unavailable;
  }
  return found ? JsonFileState::Invalid : JsonFileState::Missing;
}
