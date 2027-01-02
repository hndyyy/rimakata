#ifndef RK_FACE_H
#define RK_FACE_H

#include <lvgl/lvgl.h>
#include <stdint.h>

/* What the faces of the locked screen are drawn with. Where it all stands is decided in ui.c. */

#define FACE_LABEL 145 /* of the record; odd, so it turns round the middle of a pixel and doesn't wobble */
/* A black record that fills the round screen, without its label. The light on it stands still, as it does when a real one turns.
 * Caller frees; NULL without memory. */
uint32_t *face_record(void);

/* A dial with two hands. */
lv_obj_t *face_dial(lv_obj_t *parent);
void face_hands(lv_obj_t *dial, int hour, int minute);

#endif
