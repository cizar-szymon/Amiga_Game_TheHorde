/* What the core needs from the platform besides stdio */
#ifndef HORDE_SYS_H
#define HORDE_SYS_H

#define SYS_NAME 32

/* the names of the files in dir ("" = current), at most max; returns the count */
int sys_list_dir(const char *dir, char names[][SYS_NAME], int max);
/* makes a new directory: 1 = made, 0 = it is there already or cannot be made */
int sys_make_dir(const char *path);

#endif
