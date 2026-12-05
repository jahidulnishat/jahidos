/* logo.h - the big JahidOS letters, shown at boot and by the `logo` command */
#ifndef KERNEL_LOGO_H
#define KERNEL_LOGO_H

void logo_print(void);      /* changes only the text color; the caller restores it */

#endif
