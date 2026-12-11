/* Minimal dialog widgets drawn with gfx/text: framed boxes, a selectable
 * list, a text field (optionally masked), a button row and a busy
 * indicator. Key handling is pure logic, separate from drawing, so it is
 * host-tested; drawing is checked from screen dumps. */
#ifndef UI_H
#define UI_H

#include "screen.h"

/* A key from Bconin(CON): ASCII in the low byte, scancode in bits 16-23. */
typedef struct {
    unsigned char ascii, scan;
} ui_key;

#define SC_UP 0x48
#define SC_DOWN 0x50
#define SC_LEFT 0x4b
#define SC_RIGHT 0x4d
#define KEY_ENTER 13
#define KEY_ESC 27
#define KEY_BS 8
#define KEY_TAB 9

enum { UI_NONE, UI_CHANGED, UI_ACCEPT, UI_CANCEL };

static inline ui_key ui_key_from(long bconin)
{
    ui_key k;
    k.ascii = (unsigned char)(bconin & 0xff);
    k.scan = (unsigned char)((bconin >> 16) & 0xff);
    return k;
}

typedef struct {
    short count, sel, top, rows;   /* rows = visible lines */
} ui_list;

typedef struct {
    char text[64];
    short len, max;
    short masked;
} ui_field;

typedef struct {
    short count, sel;
} ui_buttons;

/* Pure key handling: returns UI_NONE / UI_CHANGED / UI_ACCEPT / UI_CANCEL. */
int ui_list_key(ui_list *l, ui_key k);
int ui_field_key(ui_field *f, ui_key k);
int ui_buttons_key(ui_buttons *b, ui_key k);

/* Drawing. Each returns nothing; geometry is in pixels. */
short ui_line_height(void);                   /* text height + 2 */
/* Frame with an optional title; returns the y where content starts. */
short ui_box(screen_t *s, short x, short y, short w, short h, const char *title);
/* items[i] drawn left, right[i] (may be NULL) right-aligned, sel inverted */
void ui_list_draw(screen_t *s, short x, short y, short w, const ui_list *l,
                  const char *const *items, const char *const *right);
void ui_field_draw(screen_t *s, short x, short y, short w, const ui_field *f);
void ui_buttons_draw(screen_t *s, short x, short y, const ui_buttons *b,
                     const char *const *labels);
/* A spinning bar in 8 steps, centred on (x, y) */
void ui_busy_draw(screen_t *s, short x, short y, short step);

#endif
