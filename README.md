This is slop but it works for my use case. 
# Eye Choons (iPhone Album & Library Manager)

A fast, lightweight, native Windows application written in pure C (Win32) for direct, album-centric music synchronization and management on iPhones without destructive full-library wipes.

---

## Features

* **Zero Apple Proprietary DLLs:** Completely independent of `MobileDevice.dll`, `CoreFoundation.dll`, or any bundled Apple runtimes.
* **Driverless Native Protocol Stack:** Built-in pure C implementation of the Usbmuxd, Lockdown, Schannel TLS 1.2 mutual authentication, and AFC (Apple File Conduit) protocols using Windows system libraries (`ws2_32`, `secur32`, `crypt32`).
* **Built-in System SQLite Engine:** Utilizes Windows' built-in `winsqlite3.dll` with atomic transactions, WAL flushing, and calibrated collation indexes.
* **Album-Centric Direct Push:** Transfer full album folders or individual songs directly to your device without requiring a full library wipe or sync. Existing tracks and playlists remain completely intact.
* **Comprehensive Library Repair & Sort-Map Calibration:** Audits physical audio files against `MediaLibrary.sqlitedb`, prunes ghost tracks/empty shells, rebuilds Apple Music's calibrated `sort_map`, `*_order`, `*_order_section`, and `item_search` indexes, normalizes durations, vacuums the database, and pushes updates cleanly.
* **Custom Sorting Regimes & Per-Item Overrides:** Choose between `Apple Standard`, `Strict Alphabetical` (keep leading `The / An / A`), `Numbers & Symbols First` (`#` before `A-Z`), or `Strip Track Numbers` (`01. Song` -> `Song`), plus custom `Name => Sort As` overrides editable in Settings (`%APPDATA%\EyeChoons\sort_overrides.txt`).
* **Native Parallel AAC-LC Transcoding & Library Re-encoding:** Built-in Windows Media Foundation AAC encoder (`256`, `192`, `160`, `128 kbps` `.m4a`, zero `ffmpeg` needed) running across up to 8 parallel CPU worker threads overlapped with USB transfers to compress queued tracks on sync or re-encode existing tracks in-place on your iPhone while keeping tags, artwork, playlists, and play counts intact.
* **MP4/M4A & MP3 Parser:** Parses MP4/M4A atoms (`moov`/`mvhd`/`udta`/`meta`/`ilst`, `covr` artwork) and MP3 durations (`TLEN`, `Xing`/`Info`/`VBRI`, CBR frame calculation) plus ID3v2 UTF-16/Latin-1/UTF-8 tags.
* **Full Apple MediaLibrary Specification Compliance:** Automatically creates and updates SQLite relational records (`item`, `item_extra`, `item_artist`, `album`, `album_artist`, `artwork`, `artwork_token`, `best_artwork_token`, `sort_map`) with authentic collation ordering, Unicode normalization, section hashes, and Mac Epoch timestamps.
* **Direct USB Streaming via AFC:** Transfers audio files directly to `/iTunes_Control/Music/Fxx/` over USB via the Apple File Conduit protocol.
* **Lossless Artwork Extraction & Caching:** Extracts embedded ID3 (`APIC`) and MP4 (`covr`) JPEG/PNG artwork and installs thumbnails into device artwork caches.
* **Compilation & Multi-Artist Handling:** Accurately groups multi-artist albums and compilations under unified album artist containers to prevent fragmented or split albums.
* **Device Library Browser, Column Sorting & Deletion:** View, sort by column header, search/filter live, export back to PC, re-encode, or permanently delete selected tracks from the iPhone.
* **Keyboard Shortcuts & Context Menus:** Native Win32 keyboard navigation, right-click context menus, and File Explorer integration.

---

## Keyboard Shortcuts & Controls

| Shortcut | Action |
| :--- | :--- |
| `Ctrl + O` | Add individual audio files to transfer queue |
| `Ctrl + Shift + O` | Select and queue an entire album folder |
| `Ctrl + F` | Jump focus to real-time search box |
| `Escape` | Clear search filter and restore full list view |
| `Ctrl + A` | Select all tracks in active view |
| `Ctrl + C` | Copy formatted track information to clipboard |
| `F5` | Refresh device library |
| `Delete` | Remove selected track(s) from transfer queue |
| `Double-Click (Queue)` | Reveal local audio file in Windows File Explorer |
| `Right-Click` | Context menu (Reveal, Export, Copy, Select All) |

---

## Prerequisites & Building

### Requirements
- **OS:** Windows 10 / 11 (64-bit)
- **Compiler:** GCC (via MinGW-w64 or w64devkit)
- **Zero Third-Party Dependencies:** Relies strictly on standard Windows system DLLs (`winsqlite3.dll`, `gdiplus.dll`, `secur32.dll`, `crypt32.dll`, `ws2_32.dll`).

### Build from Source
Run the provided build script:
```cmd
build.bat
```
Or compile directly with GCC:
```cmd
gcc -O2 -mwindows -o EyeChoons.exe main.c apple_conduit.c -lcomctl32 -lsetupapi -lws2_32 -lole32 -lshell32 -lgdi32 -lcomdlg32 -lmsimg32 -lsecur32 -lcrypt32 -lmfplat -lmfreadwrite -lmfuuid
```

---

## License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.
