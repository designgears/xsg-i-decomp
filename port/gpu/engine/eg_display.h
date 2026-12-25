/* The PCRTC's registers, and what of them the picture needs (eg_display.cpp). */
#ifndef XSG_EG_DISPLAY_H
#define XSG_EG_DISPLAY_H

#include "eg_frame.h"

namespace eg {

/* A step is complete: the EXTWRITE copy the PCRTC makes of it, if one is asked for, as the last of its prims */
void WriteBack(Frame& f, Regs& g);

}  // namespace eg

#endif
