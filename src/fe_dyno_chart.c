#include "fe_dyno_chart.h"
#include <stdio.h>
#include <math.h>

void fe_dyno_chart_bind(GvScreen *screen) {
    /* The chart package's runtime graph is not stored as authored objects.
     * Hide placeholder labels; keep its header and package lifecycle. */
    for (int i = 0; i < screen->scene.n; i++)
        screen->scene.nodes[i].app_hidden = screen->scene.nodes[i].obj->name_hash != 0x42ADB44Cu;
    int header = ug_scene_find_name(&screen->scene, 0x42ADB44Cu);
    for (int i = header; i >= 0; i = screen->scene.nodes[i].parent)
        screen->scene.nodes[i].app_hidden = 0;
    gv_set_text(screen, 0x42ADB44Cu, "DYNO");
    ug_scene_relayout(&screen->scene);
}

static void label(UgCanvas *cv, const char *s, float x, float y, UgColor c) {
    ug_text_draw(cv, s, x, y, .65f, c, 0, 0, 0, UG_GLYPHS_MOUSE);
}

void fe_dyno_chart_draw(const FeDynoCurve *curve, const char *car, int level, UgCanvas *cv) {
    const UgColor white = {255,255,255,255}, grid = {95,95,95,180};
    const UgColor torque = {230,170,40,255}, power = {40,195,225,255};
    static const char *const package[4] = {"Stock", "Street", "Pro", "Extreme"};   /* as in the performance shop */
    char text[128];
    snprintf(text, sizeof text, "%s - %s", car, package[level < 0 || level > 3 ? 0 : level]);
    label(cv, text, -245, -175, white);
    if (!curve->valid) {
        label(cv, "Engine data unavailable", -190, -20, white);
        return;
    }
    /* Project layout: separate, labelled metric axes with rounded maxima. */
    float tmax = fmaxf(100, ceilf(curve->peak_torque / 100) * 100);
    float pmax = fmaxf(50, ceilf(curve->peak_power / 50) * 50);
    float lo = curve->points[0].rpm, hi = curve->points[FE_DYNO_POINTS-1].rpm;
    for (int i = 0; i <= 4; i++) {
        float f = i / 4.0f, x = -230 + 460 * f, y = 130 - 250 * f;
        ug_cv_line(cv, -230, y, 230, y, 1, grid);
        ug_cv_line(cv, x, -120, x, 130, 1, grid);
        snprintf(text, sizeof text, "%.0f", tmax * f); label(cv, text, -285, y-7, torque);
        snprintf(text, sizeof text, "%.0f", pmax * f); label(cv, text, 240, y-7, power);
        snprintf(text, sizeof text, "%.0f", lo+(hi-lo)*f); label(cv, text, x-18, 140, white);
    }
    label(cv, "Nm", -285, -145, torque); label(cv, "kW", 240, -145, power);
    label(cv, "RPM", -15, 162, white);
    for (int i = 1; i < FE_DYNO_POINTS; i++) {
        const FeDynoPoint *a = &curve->points[i-1], *b = &curve->points[i];
        float x0 = -230 + 460*(a->rpm-lo)/(hi-lo), x1 = -230 + 460*(b->rpm-lo)/(hi-lo);
        ug_cv_line(cv, x0, 130-250*a->torque/tmax, x1, 130-250*b->torque/tmax, 2, torque);
        ug_cv_line(cv, x0, 130-250*a->power/pmax, x1, 130-250*b->power/pmax, 2, power);
    }
    snprintf(text, sizeof text, "Peak: %.1f Nm / %.1f kW", curve->peak_torque, curve->peak_power);
    label(cv, text, 50, -175, white);   /* the bottom row belongs to the buttons */
}
