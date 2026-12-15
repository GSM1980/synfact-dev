/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef ELEKLOADER_ST_PAGE_CLIPBOARD_H
#define ELEKLOADER_ST_PAGE_CLIPBOARD_H

/* Bank-local state-st service, called in the UI task. These IDs identify
 * native clipboard and undo records. TRIG still navigates its stock vector. */
enum {
    ST_CLIPBOARD_COMP=39, ST_CLIPBOARD_POLY, ST_CLIPBOARD_ARP1, ST_CLIPBOARD_ARP2,
    ST_CLIPBOARD_PAGE_END
};
struct st_page_clipboard {
    unsigned int words;
    int (*capture)(void *app,unsigned int *values);
    int (*apply)(void *app,const unsigned int *values);
};
void st_page_clipboard_register(unsigned int page,const struct st_page_clipboard *codec);

#endif
