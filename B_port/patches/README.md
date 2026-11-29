# IDF 6.1.1 patch: enable FatFs f_expand()

**File patched:** `C:\esp\v6.1.1\esp-idf\components\fatfs\src\ffconf.h`

**Change:** `#define FF_USE_EXPAND 0` -> `1`

**Why:** IDF 6.1.1's `components/fatfs/vfs/vfs_fat.c` calls `f_expand()`
unconditionally inside `esp_vfs_fat_create_contiguous_file()`, but
`components/fatfs/src/ffconf.h` ships with `FF_USE_EXPAND 0`, so `ff.c`
does not compile the `f_expand()` implementation. There is **no Kconfig
option** for it (`FF_USE_FASTSEEK` is configurable, `FF_USE_EXPAND` is not).
Result: the app (which uses `esp_vfs_fat_create_contiguous_file()` in
`fd_install.h`, `linux_install.h`, `web.h` to pre-allocate contiguous disk
images on the SD card) fails to link with:

```
undefined reference to `f_expand'
```

**Impact:** minimal and self-contained — enabling the already-present
official FatFs implementation. Only the fatfs component (a few .c files)
plus the final link are rebuilt.

**Original file backed up:** `B/patches/ffconf.h.orig`

**To revert:** copy `ffconf.h.orig` back over
`C:\esp\v6.1.1\esp-idf\components\fatfs\src\ffconf.h`.

**Note:** this modifies the shared IDF installation, so other projects on
this machine also see `FF_USE_EXPAND=1`. That is harmless (it only exposes
an additional public FatFs API), but keep this file in the repo so the
patch is reproducible after an IDF reinstall/upgrade.
