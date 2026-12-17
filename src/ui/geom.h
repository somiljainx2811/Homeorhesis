// geom.h - the one trivial geometry helper (point-in-rect) shared by
// widgets.h and text_input.h. Split into its own header purely to
// avoid those two headers needing to include each other - a two-line
// file beats a circular include.

#ifndef HOMEORHESIS_UI_GEOM_H
#define HOMEORHESIS_UI_GEOM_H

namespace homeorhesis::widgets {

inline bool PointInRect(float px, float py, float x, float y, float w, float h) {
    return px >= x && px <= x + w && py >= y && py <= y + h;
}

}  // namespace homeorhesis::widgets

#endif  // HOMEORHESIS_UI_GEOM_H
