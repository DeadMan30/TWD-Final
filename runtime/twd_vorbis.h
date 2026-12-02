/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Pure-C Vorbis I & FMOD FSB5 Vorbis decoder interface for TWD audio runtime.
 */
#ifndef TWD_VORBIS_H
#define TWD_VORBIS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Decode a raw FMOD FSB5 mode=15 (Vorbis) payload consisting of
 * uint16_le packet-length-prefixed raw Vorbis audio packets into interleaved
 * signed 16-bit PCM. Caller must free(*out_pcm) with free(). Returns 0 on success.
 */
int twd_vorbis_decode_fsb5(const uint8_t *payload,
                           size_t payload_size,
                           uint32_t channels,
                           uint32_t sample_rate,
                           uint32_t setup_crc32,
                           uint64_t expected_frames,
                           int16_t **out_pcm,
                           uint32_t *out_frames);

/* Decode a standard Ogg Vorbis ("OggS") memory buffer into interleaved
 * signed 16-bit PCM. Caller must free(*out_pcm) with free(). Returns 0 on success.
 */
int twd_vorbis_decode_ogg(const uint8_t *data,
                          size_t data_size,
                          int16_t **out_pcm,
                          uint32_t *out_frames,
                          uint32_t *out_channels,
                          uint32_t *out_sample_rate);

#ifdef __cplusplus
}
#endif

#endif /* TWD_VORBIS_H */
