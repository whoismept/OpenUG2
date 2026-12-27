#include "gps_satellite.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    GpsSatellite s={0};
    assert(gps_satellite_state(&s,0)==GPS_SAT_INACTIVE);
    assert(!gps_satellite_retry(&s,0));
    assert(!gps_satellite_connected_event(&s,0));
    assert(gps_satellite_request(&s,1));
    assert(gps_satellite_state(&s,0)==GPS_SAT_SEARCHING);
    assert(!gps_satellite_request(&s,0));
    assert(gps_satellite_state(&s,1)==GPS_SAT_INACTIVE);
    gps_satellite_complete(&s,GPS_RESULT_UNABLE);
    assert(gps_satellite_state(&s,0)==GPS_SAT_UNABLE);
    assert(gps_satellite_retry(&s,0));
    assert(!gps_satellite_retry(&s,1));
    assert(gps_satellite_request(&s,0));
    assert(gps_satellite_state(&s,0)==GPS_SAT_UNABLE);
    gps_satellite_complete(&s,GPS_RESULT_NO_PATH);
    assert(gps_satellite_state(&s,0)==GPS_SAT_NO_PATH);
    assert(gps_satellite_retry(&s,0));
    assert(gps_satellite_request(&s,0));
    assert(gps_satellite_state(&s,0)==GPS_SAT_NO_PATH);
    gps_satellite_complete(&s,GPS_RESULT_CONNECTED);
    assert(gps_satellite_state(&s,0)==GPS_SAT_CONNECTED);
    assert(gps_satellite_connected_event(&s,0));
    assert(!gps_satellite_connected_event(&s,0));
    assert(!gps_satellite_retry(&s,0));
    assert(gps_satellite_request(&s,0));
    assert(gps_satellite_state(&s,0)==GPS_SAT_SEARCHING);
    assert(!gps_satellite_connected_event(&s,0));
    gps_satellite_complete(&s,GPS_RESULT_CONNECTED);
    assert(gps_satellite_connected_event(&s,0));
    gps_satellite_arrive(&s);
    assert(s.active && !s.pending);
    assert(gps_satellite_state(&s,0)==GPS_SAT_INACTIVE);
    assert(!gps_satellite_retry(&s,0));
    assert(!gps_satellite_connected_event(&s,0));
    assert(gps_satellite_request(&s,1));
    assert(gps_satellite_state(&s,0)==GPS_SAT_SEARCHING);
    gps_satellite_clear(&s);
    gps_satellite_complete(&s,GPS_RESULT_CONNECTED);
    assert(gps_satellite_state(&s,0)==GPS_SAT_INACTIVE);
    puts("gps satellite states: passed");
    return 0;
}
