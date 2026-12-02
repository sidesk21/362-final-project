#ifndef SONGS_H
#define SONGS_H

#include <stdint.h>

typedef struct
{
    char filepath[256];
    char title[128];
    char artist[128];
    char album[128];
    char track[16];
    //duration???
    uint32_t duration;
    //cover???
    int art_pos;
    int art_len;
} ID3TAG;

extern ID3TAG songs[512];
extern int song_count;
extern int current_song;

#endif