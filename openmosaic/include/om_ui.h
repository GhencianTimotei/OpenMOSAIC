/* OpenMOSAIC status screen (320x240 framebuffer, no LVGL). */
#ifndef OM_UI_H
#define OM_UI_H

void om_ui_start(void);                  /* power the panel, start the UI thread */
void om_ui_boot_confirmed(void);
void om_ui_midi_event(const char *what); /* short text, literal or static        */
void om_ui_show_dfu(void);               /* draw the DFU screen now              */

extern volatile unsigned int om_ui_alive;  /* counts up while the thread runs */
extern volatile int om_ui_charging;         /* 1 = only the charging screen */

#endif
