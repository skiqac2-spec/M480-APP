/* M480Player - picture conversion for the screen */
#ifndef M480_YUV565_H
#define M480_YUV565_H

void yuv565_init(void);

/* draw a YUV 4:2:0 picture (fw x fh) into a w x h RGB565 box.
   rot: clockwise rotation to show it upright (0/90/180/270).
   fill: crop the middle so the box is filled; aw:ah is the true picture shape
   (after pixel aspect and rotation) used to decide how much to crop. */
void yuv565_draw(const unsigned char *const data[3], const int ls[3], int fw, int fh,
                 unsigned short *dst, int w, int h, int dstride,
                 int rot, int fill, int aw, int ah);

#endif
