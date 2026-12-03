/* keyboard.h - PS/2 keyboard on IRQ 1 */
#ifndef DRIVERS_KEYBOARD_H
#define DRIVERS_KEYBOARD_H

/* Keys that are not normal characters get codes above 127 */
#define KEY_UP     0x80
#define KEY_DOWN   0x81
#define KEY_LEFT   0x82
#define KEY_RIGHT  0x83
#define KEY_ESC    0x1B
#define KEY_BACKSPACE '\b'
#define KEY_ENTER     '\n'

void keyboard_init(void);
int  kbd_getchar(void);   /* wait for a key, return it (char or KEY_*)   */
int  kbd_poll(void);      /* return a key if one is waiting, else -1     */
void kbd_flush(void);     /* throw away any keys still in the buffer     */

#endif
