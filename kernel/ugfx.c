/* ugfx.c - let ONE user program draw on the whole screen.
 *
 * SYS_GFX_OPEN switches to a graphics mode and maps the video memory into
 * the calling process at USER_FB_BASE (user, writable, uncached, and marked
 * PAGE_DEVICE so the frames are never given back to the page allocator).
 * From then on the program draws by writing pixels into that memory -
 * no system call per pixel. It also gets a copy of the 8x16 font.
 *
 * SYS_GFX_CLOSE, exit, Ctrl+C or a crash all switch back to text mode
 * (ugfx_task_ended runs from the process's on_exit hook).
 */
#include "kernel/ugfx.h"
#include "kernel/task.h"
#include "drivers/gfx.h"
#include "drivers/mouse.h"
#include "arch/paging.h"
#include "arch/irq.h"
#include "mm/pmm.h"            /* PAGE_SIZE */

static int owner = -1;              /* task id, -1 = text mode */
static uint32_t mapped_bytes;       /* size of the mapping in the owner */

int ugfx_owner(void) { return owner; }

static void unmap(uint32_t *dir) {
    for (uint32_t off = 0; off < mapped_bytes; off += PAGE_SIZE)
        paging_unmap_user(dir, USER_FB_BASE + off);   /* PAGE_DEVICE: nothing is freed */
    mapped_bytes = 0;
}

int32_t ugfx_open(int width, int height, struct gfxinfo *info) {
    if (!paging_user_can_write((uint32_t)info, sizeof *info)) return EFAULT;
    if (!gfx_available()) return ENODEV;
    uint32_t flags = irq_save();                       /* claim the screen atomically */
    int busy = owner >= 0 || gfx_active();
    if (!busy) owner = task_current()->id;
    irq_restore(flags);
    if (busy) return EBUSY;

    if (!gfx_enter(width, height)) { owner = -1; return EINVAL; }

    /* map the visible picture; it need not start on a page boundary */
    uint32_t phys = gfx_screen_phys();
    uint32_t first = phys & ~(PAGE_SIZE - 1);
    uint32_t size = ((phys + (uint32_t)(width * height * 4) - first) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
    uint32_t *dir = task_current()->page_dir;
    for (uint32_t off = 0; off < size; off += PAGE_SIZE) {
        mapped_bytes = off + PAGE_SIZE;
        if (paging_map(dir, USER_FB_BASE + off, first + off,
                       PAGE_PRESENT | PAGE_WRITE | PAGE_USER | PAGE_NOCACHE | PAGE_DEVICE) < 0) {
            unmap(dir);
            gfx_leave();
            owner = -1;
            return ENOMEM;
        }
    }

    info->width  = (uint32_t)width;
    info->height = (uint32_t)height;
    info->pitch  = (uint32_t)width * 4;
    info->pixels = USER_FB_BASE + (phys - first);
    gfx_font_copy(info->font);
    mouse_set_bounds(width, height);                  /* pointer starts in the middle */
    return 0;
}

int32_t ugfx_close(void) {
    if (owner != task_current()->id) return EINVAL;
    unmap(task_current()->page_dir);
    gfx_leave();
    owner = -1;
    return 0;
}

/* The process is ending (any way). Its address space is destroyed later;
 * the device pages there are skipped, so only the mode must go back. */
void ugfx_task_ended(int task_id) {
    if (owner != task_id) return;
    gfx_leave();
    mapped_bytes = 0;
    owner = -1;
}
