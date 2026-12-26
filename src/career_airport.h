#ifndef CAREER_AIRPORT_H
#define CAREER_AIRPORT_H

#include <stddef.h>
#include "nis_flyover.h"

typedef struct {
    NisFlyoverTrack camera;
    float pose[4];
    int waiting, active, tick;
} CareerAirport;

typedef unsigned char *(*CareerAirportRead)(const char *path, long *length);

/* Find the hand-over marker's position and heading in a free-roam marker file. */
int career_airport_marker(const unsigned char *data, size_t size, float pose[4]);
/* A failed load leaves no pending scene. The supplied reader returns owned memory. */
int career_airport_load(CareerAirport *airport, const char *root, CareerAirportRead read_file);
void career_airport_start(CareerAirport *airport);
void career_airport_skip(CareerAirport *airport);
void career_airport_step(CareerAirport *airport, int ticks);

#endif
