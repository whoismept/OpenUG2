/* Host-frame input, after simulation and scene selection. A local finisher
 * may still have race_state == 1 while waiting for the other racers. */
audio_car_sounds_input(adev,nitro_active,pause_frame || race_state!=1 || !driving_keys ||
    (world.city.race.active && world.city.race.finished) || pose_snap || intro_view ||
    rh_is_open(replay) || pending_car>=0 || pending_track>=0 || pr_is_open(postrace)
#ifdef OPENUG2_MENU
    || frontend_open
#endif
);
