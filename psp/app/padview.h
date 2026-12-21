/* The picture of a controller that shows what is pressed. */
#ifndef PADVIEW_INCLUDED
#define PADVIEW_INCLUDED

#include "bluebridge.h"

#define PADVIEW_W 320
#define PADVIEW_H 172

void padview_draw(int x, int y, const bb_input_packet *in);

/* A 7x7 pixel symbol of Cross, Circle, Square or Triangle (BB_BTN bit
 * number 0 to 3), each pixel scale x scale. */
void padview_symbol(int x, int y, int scale, int button, uint32_t color);

#endif
