/* keyboard.c - PS/2 keyboard driver (scancode set 1).
 *
 * On every key press AND release the keyboard sends a "scancode" byte
 * on port 0x60 and raises IRQ 1. Bit 7 set = key released.
 * We turn scancodes into characters (using shift / caps lock state)
 * and put them in a small ring buffer. kbd_getchar() takes them out.
 */
#include <stdint.h>
#include "drivers/keyboard.h"
#include "arch/irq.h"
#include "arch/io.h"

#define KBD_DATA   0x60
#define KBD_STATUS 0x64

#define SC_LSHIFT   0x2A
#define SC_RSHIFT   0x36
#define SC_CAPSLOCK 0x3A
#define SC_EXTENDED 0xE0      /* next byte is an "extended" key (arrows ...) */
#define SC_RELEASED 0x80

/* Scancode -> character, US layout. 0 = no character for this key. */
static const char normal_map[128] = {
    0,  KEY_ESC, '1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,  'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,  '\\','z','x','c','v','b','n','m',',','.','/', 0,
    '*', 0, ' '
};
static const char shift_map[128] = {
    0,  KEY_ESC, '!','@','#','$','%','^','&','*','(',')','_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,  'A','S','D','F','G','H','J','K','L',':','"','~',
    0,  '|','Z','X','C','V','B','N','M','<','>','?', 0,
    '*', 0, ' '
};

/* Ring buffer: the IRQ writes at head, kbd_getchar reads at tail */
#define BUF_SIZE 128
static volatile uint8_t buffer[BUF_SIZE];
static volatile uint32_t head, tail;

static int shift, caps, extended;

static void push(uint8_t c) {
    uint32_t next = (head + 1) % BUF_SIZE;
    if (next != tail) { buffer[head] = c; head = next; }   /* full: drop key */
}

static void keyboard_irq(struct registers *r) {
    (void)r;
    uint8_t sc = inb(KBD_DATA);

    if (sc == SC_EXTENDED) { extended = 1; return; }

    if (extended) {                       /* arrow keys: E0 48/50/4B/4D */
        extended = 0;
        if (sc & SC_RELEASED) return;
        switch (sc) {
        case 0x48: push(KEY_UP);    break;
        case 0x50: push(KEY_DOWN);  break;
        case 0x4B: push(KEY_LEFT);  break;
        case 0x4D: push(KEY_RIGHT); break;
        case 0x1C: push('\n');      break;   /* keypad Enter */
        }
        return;
    }

    if (sc & SC_RELEASED) {               /* key released */
        sc &= ~SC_RELEASED;
        if (sc == SC_LSHIFT || sc == SC_RSHIFT) shift = 0;
        return;
    }

    if (sc == SC_LSHIFT || sc == SC_RSHIFT) { shift = 1; return; }
    if (sc == SC_CAPSLOCK)                  { caps = !caps; return; }

    char c = shift ? shift_map[sc] : normal_map[sc];
    if (!c) return;
    /* Caps lock only affects letters, and shift reverses it: Caps+Shift+a = 'a' */
    if (caps && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) c ^= 0x20;
    push((uint8_t)c);
}

void keyboard_init(void) {
    while (inb(KBD_STATUS) & 1) inb(KBD_DATA);   /* empty the controller's buffer */
    irq_install_handler(IRQ_KEYBOARD, keyboard_irq);
}

int kbd_poll(void) {
    if (head == tail) return -1;
    int c = buffer[tail];
    tail = (tail + 1) % BUF_SIZE;
    return c;
}

int kbd_getchar(void) {
    int c;
    while ((c = kbd_poll()) < 0)
        __asm__ volatile ("hlt");        /* sleep until the next interrupt */
    return c;
}

void kbd_flush(void) { tail = head; }
