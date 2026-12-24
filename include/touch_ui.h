/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Boot menu and settings form for a touch screen or a rotary knob
 */
#ifndef __TOUCH_UI_H
#define __TOUCH_UI_H

#include <linux/errno.h>

struct expo;
struct scene;

#if CONFIG_IS_ENABLED(TOUCH_UI)
/**
 * touch_ui_menu() - Show a boot menu and wait for a tap
 *
 * @title: Heading
 * @items: Titles of the entries
 * @count: Number of entries
 * @def: Entry that starts by itself
 * @delay: Seconds until it does, < 0 to start with the long idle time
 * Return: number of the chosen entry; -ENODEV if there is no display, or
 *	nothing to control it with, -EINTR if a key asked for the text version,
 *	-EIO if the touch screen stopped answering. After an error the caller
 *	shows its text menu.
 */
int touch_ui_menu(const char *title, const char *const items[], int count,
		  int def, int delay);

/**
 * touch_ui_form() - Let the user change the menus of a configuration editor
 *
 * @exp: Expo, as set up by 'cedit load'
 * @scn: Its scene
 * Return: 0 to save, -EACCES to leave without saving; -ENODEV, -EINTR or -EIO
 *	as for touch_ui_menu()
 */
int touch_ui_form(struct expo *exp, struct scene *scn);
#else
static inline int touch_ui_menu(const char *title, const char *const items[],
				int count, int def, int delay)
{
	return -ENODEV;
}

static inline int touch_ui_form(struct expo *exp, struct scene *scn)
{
	return -ENODEV;
}
#endif

#endif
