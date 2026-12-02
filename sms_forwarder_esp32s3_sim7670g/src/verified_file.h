#ifndef VERIFIED_FILE_H
#define VERIFIED_FILE_H

#include <SPIFFS.h>
#include <errno.h>
#include <sys/stat.h>

// SPIFFS.exists() opens the file: a failed open is not proof of absence.
inline bool probeSpiffsFile(const char* path, bool& exists, size_t& size) {
  const char* mount = SPIFFS.mountpoint();
  if (!mount) return false;
  char fullPath[64];
  int length = snprintf(fullPath, sizeof(fullPath), "%s%s", mount, path);
  if (length < 0 || static_cast<size_t>(length) >= sizeof(fullPath)) return false;
  struct stat st;
  exists = stat(fullPath, &st) == 0;
  size = exists ? st.st_size : 0;
  return exists || errno == ENOENT;
}

// Distinguish an early read failure from the physical end of a malformed file.
struct CheckedJsonReader {
  File& file;
  size_t remaining;
  bool failed = false;

  int read() {
    if (!remaining) return -1;
    int byte = file.read();
    if (byte < 0) failed = true;
    else --remaining;
    return byte;
  }

  size_t readBytes(char* buffer, size_t length) {
    if (length > remaining) length = remaining;
    size_t count = file.read(reinterpret_cast<uint8_t*>(buffer), length);
    remaining -= count;
    if (count < length) failed = true;
    return count;
  }
};

class VerifiedFileWriter : public Print {
public:
  explicit VerifiedFileWriter(File& file) : file_(file) {}

  size_t write(uint8_t value) override { return write(&value, 1); }

  size_t write(const uint8_t* buffer, size_t size) override {
    for (size_t index = 0; index < size; index++) {
      checksum_ = (checksum_ ^ buffer[index]) * 16777619U;
    }
    expected_ += size;
    size_t written = file_.write(buffer, size);
    complete_ = complete_ && written == size;
    return written;
  }

  bool finish(const char* path, size_t maxBytes = SIZE_MAX) {
    file_.flush();
    file_.close();
    if (!complete_ || expected_ == 0 || expected_ > maxBytes) return false;
    File check = SPIFFS.open(path, "r");
    if (!check) return false;
    bool valid = check.size() == expected_;
    uint32_t checksum = 2166136261U;
    size_t received = 0;
    uint8_t buffer[256];
    while (valid && check.available()) {
      size_t count = check.read(buffer, sizeof(buffer));
      if (count == 0) {
        valid = false;
        break;
      }
      received += count;
      for (size_t index = 0; index < count; index++) {
        checksum = (checksum ^ buffer[index]) * 16777619U;
      }
    }
    check.close();
    return valid && received == expected_ && checksum == checksum_;
  }

private:
  File& file_;
  size_t expected_ = 0;
  uint32_t checksum_ = 2166136261U;
  bool complete_ = true;
};

#endif
