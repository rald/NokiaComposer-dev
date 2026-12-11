#include <SDL2/SDL.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLE_RATE 44100
#define AMPLITUDE   12000
#define DEFAULT_BPM 120

typedef struct {
    int16_t *data;
    size_t count;
    size_t capacity;
} AudioBuffer;

typedef struct {
    double freq;
    double duration_sec;
    int is_rest;
} NoteEvent;

/* --- Audio Buffer --- */

static int buffer_init(AudioBuffer *buf) {
    buf->capacity = SAMPLE_RATE * 10;
    buf->count = 0;
    buf->data = (int16_t *)malloc(buf->capacity * sizeof(int16_t));
    return buf->data != NULL;
}

static int buffer_append(AudioBuffer *buf, int16_t sample) {
    if (buf->count >= buf->capacity) {
        size_t new_cap = buf->capacity * 2;
        int16_t *tmp = (int16_t *)realloc(buf->data, new_cap * sizeof(int16_t));
        if (!tmp) return 0;
        buf->data = tmp;
        buf->capacity = new_cap;
    }
    buf->data[buf->count++] = sample;
    return 1;
}

/* --- Pitch & Synthesis --- */

static double note_to_freq(char note, int accidental, int octave) {
    int semitone = -1;
    switch (tolower((unsigned char)note)) {
        case 'c': semitone = 0;  break;
        case 'd': semitone = 2;  break;
        case 'e': semitone = 4;  break;
        case 'f': semitone = 5;  break;
        case 'g': semitone = 7;  break;
        case 'a': semitone = 9;  break;
        case 'b': semitone = 11; break;
        default: return 0.0;
    }
    semitone += accidental;

    /* Nokia Composer: octave 1 = C4 (MIDI 60), 2 = C5, 3 = C6 */
    int midi_octave = (octave <= 3) ? (octave + 3) : octave;
    int midi_note = (midi_octave + 1) * 12 + semitone;
    return 440.0 * pow(2.0, (midi_note - 69) / 12.0);
}

static void render_note(AudioBuffer *buf, const NoteEvent *ev) {
    size_t total_samples = (size_t)(ev->duration_sec * SAMPLE_RATE);
    if (total_samples == 0) return;

    /* Piezo articulation: brief silence at the end of pitched notes */
    size_t gap_samples = 0;
    if (!ev->is_rest) {
        gap_samples = (size_t)(total_samples * 0.10);
        size_t max_gap = (size_t)(0.015 * SAMPLE_RATE);
        if (gap_samples > max_gap) gap_samples = max_gap;
    }

    size_t tone_samples = total_samples - gap_samples;
    size_t fade_samples = (size_t)(0.002 * SAMPLE_RATE);
    if (fade_samples * 2 > tone_samples) fade_samples = tone_samples / 2;

    for (size_t i = 0; i < total_samples; i++) {
        double sample = 0.0;
        if (!ev->is_rest && ev->freq > 0.0 && i < tone_samples) {
            double t = (double)i / SAMPLE_RATE;
            sample = (sin(2.0 * M_PI * ev->freq * t) >= 0.0) ? AMPLITUDE : -AMPLITUDE;

            if (i < fade_samples) {
                sample *= (double)i / fade_samples;
            } else if (i >= tone_samples - fade_samples) {
                sample *= (double)(tone_samples - i) / fade_samples;
            }
        }
        buffer_append(buf, (int16_t)sample);
    }
}

/* --- Nokia Composer Parser --- */

static int try_parse_bpm(const char *tok, int *bpm) {
    int val = 0;
    if (sscanf(tok, "BPM=%d", &val) == 1 ||
        sscanf(tok, "bpm=%d", &val) == 1 ||
        sscanf(tok, "T=%d", &val) == 1 ||
        sscanf(tok, "t=%d", &val) == 1) {
        if (val > 20 && val < 400) {
            *bpm = val;
            return 1;
        }
    }
    return 0;
}

static int parse_note_token(const char *tok, int bpm, NoteEvent *out) {
    int i = 0;
    int duration = 4;

    /* 1. Duration (1, 2, 4, 8, 16, 32) */
    if (isdigit((unsigned char)tok[i])) {
        duration = 0;
        while (isdigit((unsigned char)tok[i])) {
            duration = duration * 10 + (tok[i] - '0');
            i++;
        }
        if (duration <= 0) duration = 4;
    }

    /* 2. Dotted modifier */
    int dotted = 0;
    if (tok[i] == '.') {
        dotted = 1;
        i++;
    }

    /* 3. Prefix sharp (#f2) */
    int accidental = 0;
    if (tok[i] == '#') {
        accidental = 1;
        i++;
    }

    /* 4. Note letter or rest ('-' / 'p') */
    char note = tok[i];
    if (!note) return 0;
    i++;

    /* 5. Postfix sharp/flat (f#2, eb2) */
    if (tok[i] == '#') {
        accidental = 1;
        i++;
    } else if (tolower((unsigned char)tok[i]) == 'b' && isdigit((unsigned char)tok[i + 1])) {
        accidental = -1;
        i++;
    }

    /* Optional trailing dot if written after note */
    if (tok[i] == '.') {
        dotted = 1;
        i++;
    }

    /* 6. Octave (1..7, default 1) */
    int octave = 1;
    if (isdigit((unsigned char)tok[i])) {
        octave = tok[i] - '0';
    }

    double whole_note_sec = (60.0 / bpm) * 4.0;
    double dur_sec = whole_note_sec / duration;
    if (dotted) dur_sec *= 1.5;

    out->duration_sec = dur_sec;
    if (note == '-' || tolower((unsigned char)note) == 'p') {
        out->is_rest = 1;
        out->freq = 0.0;
    } else {
        out->is_rest = 0;
        out->freq = note_to_freq(note, accidental, octave);
        if (out->freq <= 0.0) return 0;
    }
    return 1;
}

/* --- WAV Export & SDL2 Playback --- */

static void write_wav(const char *filename, const AudioBuffer *buf) {
    FILE *f = fopen(filename, "wb");
    if (!f) {
        perror("Failed to open output WAV");
        return;
    }

    uint32_t data_size = (uint32_t)(buf->count * sizeof(int16_t));
    uint32_t chunk_size = 36 + data_size;
    uint32_t sample_rate = SAMPLE_RATE;
    uint32_t byte_rate = SAMPLE_RATE * sizeof(int16_t);
    uint16_t audio_format = 1;
    uint16_t num_channels = 1;
    uint16_t block_align = sizeof(int16_t);
    uint16_t bits_per_sample = 16;
    uint32_t subchunk1_size = 16;

    fwrite("RIFF", 1, 4, f);
    fwrite(&chunk_size, 4, 1, f);
    fwrite("WAVE", 1, 4, f);
    fwrite("fmt ", 1, 4, f);
    fwrite(&subchunk1_size, 4, 1, f);
    fwrite(&audio_format, 2, 1, f);
    fwrite(&num_channels, 2, 1, f);
    fwrite(&sample_rate, 4, 1, f);
    fwrite(&byte_rate, 4, 1, f);
    fwrite(&block_align, 2, 1, f);
    fwrite(&bits_per_sample, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&data_size, 4, 1, f);
    fwrite(buf->data, sizeof(int16_t), buf->count, f);

    fclose(f);
}

static int play_buffer_sdl2(const AudioBuffer *buf) {
    if (SDL_Init(SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_AudioSpec spec = {0};
    spec.freq = SAMPLE_RATE;
    spec.format = AUDIO_S16SYS;
    spec.channels = 1;
    spec.samples = 2048;

    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);
    if (!dev) {
        fprintf(stderr, "SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_QueueAudio(dev, buf->data, (Uint32)(buf->count * sizeof(int16_t)));
    SDL_PauseAudioDevice(dev, 0);

    printf("Playing...\n");
    while (SDL_GetQueuedAudioSize(dev) > 0) {
        SDL_Delay(50);
    }

    SDL_CloseAudioDevice(dev);
    SDL_Quit();
    return 0;
}

/* --- Main --- */

int main(int argc, char *argv[]) {
    const char *input_path = NULL;
    const char *output_path = "output.wav";
    int bpm = DEFAULT_BPM;
    int play_audio = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--play") == 0 || strcmp(argv[i], "-p") == 0) {
            play_audio = 1;
        } else if (!input_path) {
            input_path = argv[i];
        } else if (strcmp(output_path, "output.wav") == 0) {
            output_path = argv[i];
        } else {
            int parsed_bpm = atoi(argv[i]);
            if (parsed_bpm > 0) bpm = parsed_bpm;
        }
    }

    if (!input_path) {
        fprintf(stderr, "Usage: %s <input.txt> [output.wav] [bpm] [--play|-p]\n", argv[0]);
        return 1;
    }

    FILE *f = fopen(input_path, "r");
    if (!f) {
        perror("Failed to open input file");
        return 1;
    }

    AudioBuffer buf;
    if (!buffer_init(&buf)) {
        fprintf(stderr, "Out of memory\n");
        fclose(f);
        return 1;
    }

    char token[64];
    while (fscanf(f, "%63s", token) == 1) {
        if (try_parse_bpm(token, &bpm)) continue;
        NoteEvent ev;
        if (parse_note_token(token, bpm, &ev)) {
            render_note(&buf, &ev);
        }
    }
    fclose(f);

    write_wav(output_path, &buf);
    printf("Saved %zu samples (%.2fs) to %s\n", buf.count, (double)buf.count / SAMPLE_RATE, output_path);

    int status = 0;
    if (play_audio) {
        status = play_buffer_sdl2(&buf);
    }

    free(buf.data);
    return status;
}