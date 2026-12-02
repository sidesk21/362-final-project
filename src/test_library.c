#include <stdio.h>
#include "songs.h"

void test_library(void)
{
    printf("Number of songs: %d\n", song_count);

    if (song_count > 0)
    {
        printf("First song: %s\n", songs[0].title);
        printf("Artist: %s\n", songs[0].artist);
        printf("Album: %s\n", songs[0].album);
        printf("File path: %s\n", songs[0].filepath);
        printf("Artwork position: %lu\n",
               (unsigned long)songs[0].art_pos);
        printf("Artwork length: %lu\n",
               (unsigned long)songs[0].art_len);
    }
}