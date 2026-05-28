#ifndef CLIPPING_H
#define CLIPPING_H

// Cohen-Sutherland Line Clipping to prevent U8g2 coordinate wrapping/overflow
bool clipLine(float& x0, float& y0, float& x1, float& y1);

#endif // CLIPPING_H
