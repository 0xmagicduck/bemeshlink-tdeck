// SD card service. The card sits on the SPI bus shared with the radio and the display, so every call
// must come from the main loop task, and big jobs should be split across loop passes (a 16 KB read or
// write costs a few milliseconds). Paths start with '/' and are relative to the card's root.
// Without a card every call fails cleanly: mounted() is false, reads return false or nullptr.
// Device: SD (FAT) at GPIO 39. Simulator: sim/out/sd, with sim/fixtures/sd as a read-only seed.
#pragma once
#include <stdint.h>

namespace storage {

bool begin();                 // mounts the card; cheap to call again (picks up a card inserted later)
bool mounted();
uint64_t total_bytes();
uint64_t used_bytes();
uint64_t free_bytes();

bool exists(const char* path);
int64_t size(const char* path);                // -1 when missing
bool mkdirs(const char* dir);                  // creates every missing folder of dir
bool remove(const char* path);                 // a file, or an empty folder
bool rename(const char* from, const char* to); // replaces `to` if it exists

// Whole-file helpers.
bool read_at(const char* path, uint32_t offset, void* buf, uint32_t len, uint32_t& got);
bool write(const char* path, const void* buf, uint32_t len);   // atomic: path.part, then rename; makes folders
bool append(const char* path, const void* buf, uint32_t len);  // makes folders

// Streaming. mode "r", "w" (truncate) or "a"; "w" and "a" make the folders.
struct File;
File* open(const char* path, const char* mode);
int32_t read(File* f, void* buf, uint32_t len);          // bytes read, 0 at the end, -1 on error
int32_t write(File* f, const void* buf, uint32_t len);   // bytes written, -1 on error
bool seek(File* f, uint32_t pos);
uint32_t size(File* f);
void close(File* f);

// Calls fn for each entry of dir until it returns false. Returns false when dir is not a folder.
typedef bool (*ListFn)(const char* name, bool is_dir, uint32_t size, void* ctx);
bool list(const char* dir, ListFn fn, void* ctx);
}  // namespace storage
