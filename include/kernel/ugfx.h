/* ugfx.h - graphics for user programs: the framebuffer mapped into a process */
#ifndef KERNEL_UGFX_H
#define KERNEL_UGFX_H
#include "kernel/syscall.h"     /* struct gfxinfo */

int32_t ugfx_open(int width, int height, struct gfxinfo *info);   /* SYS_GFX_OPEN */
int32_t ugfx_close(void);                                         /* SYS_GFX_CLOSE */
void    ugfx_task_ended(int task_id);   /* back to text mode if that task had the screen */
int     ugfx_owner(void);               /* task id using graphics, -1 = none */

#endif
