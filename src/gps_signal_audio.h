#ifndef OPENUG2_GPS_SIGNAL_AUDIO_H
#define OPENUG2_GPS_SIGNAL_AUDIO_H
/* Use the existing UI bus and its device lock, mute and effects gain. */
void audio_gps_connected(void) {
    if (!menu_device) return;
    SDL_LockAudioDevice(menu_device);
    sfx_fe_event(menu_sounds, SFX_FE_GPS_CONNECTED);
    SDL_UnlockAudioDevice(menu_device);
}
#endif
