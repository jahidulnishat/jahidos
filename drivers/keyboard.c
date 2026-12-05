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
#include "drivers/vga.h"
#include "arch/io.h"
#include "kernel/task.h"

#define KBD_DATA   0x60
#define KBD_STATUS 0x64

#define SC_LSHIFT   0x2A
#define SC_RSHIFT   0x36
#define SC_CAPSLOCK 0x3A
#define SC_CTRL     0x1D      /* left Ctrl; right Ctrl = E0 1D */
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

static int shift, caps, ctrl, extended;
static int (*ctrl_c_hook)(void);    /* returns 1 if it handled Ctrl+C */

/* Tasks waiting for a key block on the buffer's address (a wait channel) */
static void push(uint8_t c) {
    vga_view_live();                      /* typing returns from scrollback */
    uint32_t next = (head + 1) % BUF_SIZE;
    if (next != tail) { buffer[head] = c; head = next; }   /* full: drop key */
    task_wake_all((const void *)buffer);                    /* wake the readers */
}

static void keyboard_irq(struct registers *r) {
    (void)r;
    if ((inb(KBD_STATUS) & 0x21) == 0x21) return;   /* a mouse byte: IRQ 12 will read it */
    uint8_t sc = inb(KBD_DATA);

    if (sc == SC_EXTENDED) { extended = 1; return; }

    if (extended) {                       /* arrow keys: E0 48/50/4B/4D */
        extended = 0;
        if ((sc & ~SC_RELEASED) == SC_CTRL) { ctrl = !(sc & SC_RELEASED); return; }   /* right Ctrl */
        if (sc & SC_RELEASED) return;
        switch (sc) {
        case 0x49: vga_view_scroll(1);  break;   /* Page Up   */
        case 0x51: vga_view_scroll(-1); break;   /* Page Down */
        case 0x48: if (shift) vga_view_scroll(1);  else push(KEY_UP);   break;   /* Shift+Up: scroll too */
        case 0x50: if (shift) vga_view_scroll(-1); else push(KEY_DOWN); break;
        case 0x4B: push(KEY_LEFT);  break;
        case 0x4D: push(KEY_RIGHT); break;
        case 0x1C: push('\n');      break;   /* keypad Enter */
        }
        return;
    }

    if (sc & SC_RELEASED) {               /* key released */
        sc &= ~SC_RELEASED;
        if (sc == SC_LSHIFT || sc == SC_RSHIFT) shift = 0;
        if (sc == SC_CTRL) ctrl = 0;
        return;
    }

    if (sc == SC_LSHIFT || sc == SC_RSHIFT) { shift = 1; return; }
    if (sc == SC_CTRL)                      { ctrl = 1; return; }
    if (sc == SC_CAPSLOCK)                  { caps = !caps; return; }
    if (sc == 0x49)                         { vga_view_scroll(1);  return; }   /* keypad 9 = PgUp */
    if (sc == 0x51)                         { vga_view_scroll(-1); return; }   /* keypad 3 = PgDn */

    char c = shift ? shift_map[sc] : normal_map[sc];
    if (!c) return;
    /* Caps lock only affects letters, and shift reverses it: Caps+Shift+a = 'a' */
    if (caps && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) c ^= 0x20;
    if (ctrl && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
        c &= 0x1F;                                    /* Ctrl+A = 1 ... Ctrl+C = 3 ... */
        if (c == KEY_CTRL_C && ctrl_c_hook && ctrl_c_hook()) return;
    }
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

/* Wait for a key. The task is BLOCKED (uses no CPU at all) until the
 * keyboard interrupt wakes it. Interrupts are off between "buffer is
 * empty" and "go to sleep", so a key cannot slip in unnoticed.
 * Returns -1 if the task is being killed (see task_kill). */
int kbd_getchar(void) {
    for (;;) {
        uint32_t flags = irq_save();
        int c = kbd_poll();
        if (c >= 0) { irq_restore(flags); return c; }
        struct task *me = task_current();
        if (me && me->kill_pending) { irq_restore(flags); return -1; }
        if (me) {
            task_wait_on((const void *)buffer);
        } else {
            __asm__ volatile ("sti; hlt");   /* no tasks yet: just wait */
        }
        irq_restore(flags);
    }
}

void kbd_flush(void) { tail = head; }

void kbd_set_ctrl_c_hook(int (*hook)(void)) { ctrl_c_hook = hook; }
