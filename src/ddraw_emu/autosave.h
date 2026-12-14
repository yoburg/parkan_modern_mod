#ifndef PARKAN_AUTOSAVE_H
#define PARKAN_AUTOSAVE_H

#include <windows.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SAVE_MANUAL_SLOT_COUNT 9
#define SAVE_SLOT_AUTO         9

void autosave_install_hooks(void);

BOOL autosave_slot_exists(int slot);
BOOL autosave_has_any_save(void);
BOOL autosave_read_slot_desc(int slot, char *out, size_t cap);
BOOL autosave_save_manual_slot(int slot);
BOOL autosave_load_slot(int slot);

#ifdef __cplusplus
}
#endif

#endif /* PARKAN_AUTOSAVE_H */
