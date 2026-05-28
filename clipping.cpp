#include "clipping.h"

// Cohen-Sutherland Line Clipping constants
static const int CS_INSIDE = 0; // 0000
static const int CS_LEFT = 1;   // 0001
static const int CS_RIGHT = 2;  // 0010
static const int CS_BOTTOM = 4; // 0100
static const int CS_TOP = 8;    // 1000

static int computeCSCode(float x, float y) {
  int code = CS_INSIDE;
  if (x < 0.0f)       code |= CS_LEFT;
  else if (x > 127.0f) code |= CS_RIGHT;
  if (y < 0.0f)       code |= CS_TOP;
  else if (y > 63.0f)  code |= CS_BOTTOM;
  return code;
}

bool clipLine(float& x0, float& y0, float& x1, float& y1) {
  int code0 = computeCSCode(x0, y0);
  int code1 = computeCSCode(x1, y1);
  bool accept = false;

  while (true) {
    if ((code0 == 0) && (code1 == 0)) {
      accept = true;
      break;
    } else if (code0 & code1) {
      break;
    } else {
      int code_out;
      float x = 0.0f, y = 0.0f;

      if (code0 != 0)
        code_out = code0;
      else
        code_out = code1;

      if (code_out & CS_TOP) {
        x = x0 + (x1 - x0) * (0.0f - y0) / (y1 - y0);
        y = 0.0f;
      } else if (code_out & CS_BOTTOM) {
        x = x0 + (x1 - x0) * (63.0f - y0) / (y1 - y0);
        y = 63.0f;
      } else if (code_out & CS_RIGHT) {
        y = y0 + (y1 - y0) * (127.0f - x0) / (x1 - x0);
        x = 127.0f;
      } else if (code_out & CS_LEFT) {
        y = y0 + (y1 - y0) * (0.0f - x0) / (x1 - x0);
        x = 0.0f;
      }

      if (code_out == code0) {
        x0 = x;
        y0 = y;
        code0 = computeCSCode(x0, y0);
      } else {
        x1 = x;
        y1 = y;
        code1 = computeCSCode(x1, y1);
      }
    }
  }
  return accept;
}
