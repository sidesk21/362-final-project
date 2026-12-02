#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "ff.h"
#include "diskio.h"
#include "songs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MINIMP3_IMPLEMENTATION
#include "../libs/minimp3/minimp3_ex.h"

/*******************************************************************/

#define SD_MISO 28 //reconnect if needed
#define SD_CS 29
#define SD_SCK 30
#define SD_MOSI 31
FATFS fs;

ID3TAG songs[512];
int song_count;
int current_song;

/*******************************************************************/

void init_spi_sdcard() {
    // fill in.
    spi_init(spi1, 400000);

    spi_set_format(spi1, 8, 0, 0, SPI_MSB_FIRST);

    gpio_set_function(SD_MISO, GPIO_FUNC_SPI);
    gpio_set_function(SD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(SD_MOSI, GPIO_FUNC_SPI);

    gpio_init(SD_CS);
    gpio_set_function(SD_CS, GPIO_FUNC_SIO);
    gpio_set_dir(SD_CS, 1);
    gpio_put(SD_CS, 1);
}

void disable_sdcard() {
    // fill in.
    gpio_put(SD_CS, 1);
    //send 0xFF
    uint8_t temp = 0xFF;
    spi_write_blocking(spi1, &temp, 1);
    
    gpio_set_function(SD_MOSI, GPIO_FUNC_SIO);
    gpio_set_dir(SD_MOSI, 1);
    gpio_put(SD_MOSI, 1);
}

void enable_sdcard() {
    // fill in.
    gpio_set_function(SD_MOSI, GPIO_FUNC_SPI);
    gpio_put(SD_CS, 0);
}

void sdcard_io_high_speed() {
    // fill in.
    spi_set_baudrate(spi1, 12000000);
}

void init_sdcard_io() {
    // fill in.
    init_spi_sdcard();
    disable_sdcard();
}

size_t mp3_read(void *buf, size_t size, void *user) {
    UINT br;
    f_read((FIL *)user, buf, size, &br);
    return br;
}

int mp3_seek(uint64_t pos, void *user) {
    return f_lseek((FIL *)user, pos) != FR_OK;
}

int mp3_seconds(const char *path) {
    static FIL f;
    static mp3dec_ex_t dec;
    mp3dec_io_t io = { mp3_read, &f, mp3_seek, &f };   // read, read data, seek, seek data

    f_open(&f, path, FA_READ);
    mp3dec_ex_open_cb(&dec, &io, MP3D_SEEK_TO_BYTE);

    int seconds = dec.samples / (dec.info.hz * dec.info.channels);

    mp3dec_ex_close(&dec);
    f_close(&f);
    return seconds;
}

static uint32_t synchsafe_size(uint8_t *b)
{
    return ((uint32_t)(b[0] & 0x7F) << 21) | ((uint32_t)(b[1] & 0x7F) << 14) | ((uint32_t)(b[2] & 0x7F) << 7) | ((uint32_t)(b[3] & 0x7F));
}

static void copy_text(char *dest, size_t dest_size, uint8_t *buffer, size_t buf_len)
{
    //Function copys text into the struct from the buffer and removing the encoding bit
    if (buf_len == 0 || dest_size == 0)
    {
        return;
    }

    uint8_t encoding = buffer[0];
    buffer++;
    buf_len--;

    if (encoding == 0)
    {
        size_t n = buf_len;
        if (buf_len > dest_size - 1)
        {
            n = dest_size - 1;
        }

        memcpy(dest, buffer, n);
        dest[n] = '\0';
    }
    else
    {
        dest[0] = '\0';
    }
}

void read_apic(FIL *file, uint32_t frame_size, ID3TAG *tag)
{
    uint8_t encoding;
    uint8_t c;
    uint32_t i = 0;

    // Read text encoding
    if (f_read(file, &encoding, 1, NULL) != FR_OK)
        return;

    i++;

    // Skip MIME type (null terminated)
    while (i < frame_size)
    {
        if (f_read(file, &c, 1, NULL) != FR_OK)
            return;

        i++;

        if (c == 0)
            break;
    }

    // Skip picture type
    if (i >= frame_size)
        return;

    f_read(file, &c, 1, NULL);
    i++;

    // Skip description
    if (encoding == 1 || encoding == 2)
    {
        // UTF-16 description: look for two null bytes
        uint8_t prev = 1;

        while (i < frame_size)
        {
            if (f_read(file, &c, 1, NULL) != FR_OK)
                return;

            i++;

            if (prev == 0 && c == 0)
                break;

            prev = c;
        }
    }
    else
    {
        // Single-byte encoding
        while (i < frame_size)
        {
            if (f_read(file, &c, 1, NULL) != FR_OK)
                return;

            i++;

            if (c == 0)
                break;
        }
    }

    // Current file position is the beginning of image data
    tag->art_pos = f_tell(file);
    tag->art_len = frame_size - i;

    // Skip remaining image data
    f_lseek(file, f_tell(file) + tag->art_len);
}

int read_id3v23(const char *filename, ID3TAG *song)
{
    FIL file;
    FRESULT res;
    UINT br;

    uint8_t header[10];
    uint8_t frame_header[10];

    memset(song, 0, sizeof(ID3TAG));

    res = f_open(&file, filename, FA_READ);
    if (res != FR_OK)
    {
       return 0;
    }

    //reads the first byte that has the identifier
    res = f_read(&file, header, 10, &br);

    if (res != FR_OK || br != 10 || memcmp(header, "ID3", 3) != 0 || header[3] != 3)
    {
        f_close(&file);
        return 0;
    }

    uint32_t tag_size = synchsafe_size(&header[6]);
    strcpy(song->filepath, filename);

    while (tag_size >= 10)
    {
        //current tag
        res = f_read(&file, frame_header, 10, &br);

        if (res != FR_OK || br != 10)
        {
            break;
        }
        tag_size -= 10;

        if (frame_header[0] == 0)
        {
            break;
        }

        char frame_id[5];
        memcpy(frame_id, frame_header, 4);
        frame_id[4] = '\0';

        uint32_t frame_size = ((uint32_t)frame_header[4] << 24) | ((uint32_t)frame_header[5] << 16) | ((uint32_t)frame_header[6] << 8) | frame_header[7];

        if (frame_size > tag_size)
        {
            break;
        }

        if (strcmp(frame_id, "APIC") == 0)
        {
            read_apic(&file, frame_size, song);
            tag_size -= frame_size;
            continue;
        }


        uint8_t buffer[512];

        if (frame_size > sizeof(buffer))
        {
            f_lseek(&file, f_tell(&file) + frame_size);
            tag_size -= frame_size;
            continue;
        }

        res = f_read(&file, buffer, frame_size, &br);

        if (res != FR_OK || br != frame_size)
        {
            break;
        }
        tag_size -= frame_size;

        if (strcmp(frame_id, "TIT2") == 0)
        {
            copy_text(song->title, sizeof(song->title), buffer, frame_size);
        }
        else if (strcmp(frame_id, "TPE1") == 0)
        {
            copy_text(song->artist, sizeof(song->artist), buffer, frame_size);
        }
        else if (strcmp(frame_id, "TALB") == 0)
        {
            copy_text(song->album, sizeof(song->album), buffer, frame_size);
        }
        else if (strcmp(frame_id, "TRCK") == 0)
        {
            copy_text(song->track, sizeof(song->track), buffer, frame_size);
        }
        else if (strcmp(frame_id, "TLEN") == 0)
        {
            char temp[16];
            copy_text(temp, sizeof(temp), buffer, frame_size);
            song->duration = atoi(temp) / 1000;
        }
    }
    f_close(&file);
    return 1;
}

void read_directory(char *path)
{
    //Goes through the sd card folders and reads all the file info
    DIR dir;
    FILINFO fno;
    FRESULT res;
    char fullpath[256];

    res = f_opendir(&dir, path);

    if (res != FR_OK)
    {
        printf("Can't open directory: %s\n", path);
        return;
    }

    while(1)
    {
        res = f_readdir(&dir, &fno);

        if (res != FR_OK || fno.fname[0] == 0)
        {
            break;
        }

        if (strcmp(fno.fname, ".") == 0 || strcmp(fno.fname, "..") == 0)
        {
            continue;
        }

        //Ignore hidden and system files
        if (fno.fattrib & (AM_HID | AM_SYS))
        {
            continue;
        }

        //avoids extra "/" at beginning of filepath
        if (strcmp(path, "/") == 0)
        {
            snprintf(fullpath, sizeof(fullpath), "/%s", fno.fname);
        }
        else
        {
            snprintf(fullpath, sizeof(fullpath), "%s/%s", path, fno.fname);
        }

        //if it's a folder then look into it for files
        if (fno.fattrib & AM_DIR)
        {
            printf(" <DIR> %s\n", fullpath);
            read_directory(fullpath);
        }
        else
        {
            //looks only for .mp3 files
            char *ext = strrchr(fno.fname, '.');
            if (ext && strcasecmp(ext, ".mp3") == 0)
            {
                if (read_id3v23(fullpath, &songs[song_count]))
                {
                    //calculates duration with minimp3 if TLEN was not available
                    if (songs[song_count].duration == 0)
                    {
                        songs[song_count].duration = mp3_seconds(fullpath);
                    }

                    /*PRINTS JUST FOR CHECKING OUTPUT*/
                    printf("   File : %s\n", songs[song_count].filepath);
                    printf("   Title : %s\n", songs[song_count].title);
                    printf("   Artist: %s\n", songs[song_count].artist);
                    printf("   Album : %s\n", songs[song_count].album);
                    printf("   Track : %s\n", songs[song_count].track);
                    printf("   Duration : %lu seconds\n", songs[song_count].duration);
                    printf("   Pos : %d\n", songs[song_count].art_pos);
                    printf("   Len : %d\n", songs[song_count].art_len);
                    /**********************************/

                    song_count++;
                }
            }
        }    
    }
    f_closedir(&dir);
}

int read_sdcard()
{
    //Mounts and reads directory
    FRESULT res;
    res = f_mount(&fs, "", 1);
    if (res != FR_OK)
    {
        return -1;
    }
    
    read_directory("/");

    return 0;
}

/*******************************************************************/

void init_uart();
void init_uart_irq();
void date(int argc, char *argv[]);
void command_shell();

/*TEST ONLY*/
void test_library();

int main() {
    // Initialize the standard input/output library
    init_uart();
    init_uart_irq();
    
    init_sdcard_io();
    
    // SD card functions will initialize everything.
    read_sdcard();
    test_library();
    command_shell();

    for(;;);
}