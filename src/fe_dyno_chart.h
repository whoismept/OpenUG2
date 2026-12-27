#ifndef FE_DYNO_CHART_H
#define FE_DYNO_CHART_H
#include "fe_dyno_math.h"
#include "gui_view.h"
/* Bind the original chart's header; runtime axes and curves are supplied here. */
void fe_dyno_chart_bind(GvScreen *screen);
void fe_dyno_chart_draw(const FeDynoCurve *curve, const char *car, int level, UgCanvas *canvas);
#endif
