/* Pure layout, coverage and result policies for a local two-player race. */
#ifndef OPENUG2_SPLIT_VIEW_H
#define OPENUG2_SPLIT_VIEW_H

typedef struct SvRect { int x, y, w, h; } SvRect;
/* Top-left coordinates; an odd height leaves a divider pixel. */
int sv_layout(int views, int w, int h, SvRect out[2]);
int sv_course_covered(const float *xy, int count, const float center[2], float radius);
/* Host velocities are distance per tick. The margin belongs to the caller. */
int sv_inside_next(const float pos[3], const float velocity[2], const float center[2], float radius);

typedef struct SvResults { int tick[2], place[2]; } SvResults;
void sv_results_init(SvResults *results);
/* Record once, after progress and contacts. Other finishers exclude both locals.
 * Simultaneous local finishes use player order, an explicit port policy. */
void sv_results_step(SvResults *results, int tick, const int finished[2], int other_finishers);
int sv_results_done(const SvResults *results);
int sv_results_expired(const SvResults *results, int tick, int delay);
#endif
