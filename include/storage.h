#ifndef DSISSH_STORAGE_H
#define DSISSH_STORAGE_H
/* FatFs rename cannot replace an existing file. Keep a recoverable backup. */
int storage_recover(const char *path);
int storage_replace(const char *temporary, const char *path);
#endif
