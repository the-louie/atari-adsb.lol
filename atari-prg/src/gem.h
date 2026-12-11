/* The few GEM AES calls this TOS program uses: the built-in file selector
 * for picking a .MAP. Works when started from the desktop (AES present);
 * gem_pick returns -1 when there is no AES, e.g. from the AUTO folder. */
#ifndef GEM_H
#define GEM_H

/* Shows the file selector over the desktop screen for `pattern` (e.g.
 * "*.MAP") in the current folder, with `preset` as the proposed file and
 * `title` above (TOS 1.4+; older TOS shows no title). On OK fills `out`
 * (at least 128 bytes) with the full path and returns 1; Cancel returns 0;
 * no AES returns -1. The caller must have given the screen back to TOS. */
int gem_pick(const char *pattern, const char *preset, const char *title, char *out);

#endif
