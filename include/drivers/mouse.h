/* mouse.h - PS/2 mouse (IRQ 12) */
#ifndef DRIVERS_MOUSE_H
#define DRIVERS_MOUSE_H
#include <stdint.h>

#define MOUSE_LEFT   1
#define MOUSE_RIGHT  2
#define MOUSE_MIDDLE 4

int  mouse_init(void);                        /* 1 = a mouse answered */
void mouse_set_bounds(int width, int height); /* pointer stays inside; also centres it */
void mouse_get(int *x, int *y, int *buttons); /* current pointer position and buttons */
uint32_t mouse_packets(void);                 /* how many movement packets so far */

#endif
