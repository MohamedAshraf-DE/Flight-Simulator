#pragma once
// ---------------------------------------------------------------------------------------------------------------------
// sfx.h - short procedural sound effects for the Ring Challenge (no audio files, nothing downloaded)
//
//  checkpoint : a soft two-note bell chime (E6 -> B6, sine partials with exponential decay)
//  boost      : a filtered-noise "whoosh" with a low rising tone
//  complete   : a four-note rising arpeggio (C6 E6 G6 C7)
//
// The samples are synthesised once at start-up and played on SDL_mixer's sound-effect channels, which are mixed
// independently of the background music stream (music.cpp feeds the music hook), so playing an effect never
// interrupts, restarts or ducks the music. The effects are mixed well below the music level. If no audio device
// can be opened, everything silently does nothing.
// ---------------------------------------------------------------------------------------------------------------------

#include <SDL.h>
#include <SDL_mixer.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace sfx
{

class Effects
{
 public:
  static constexpr int volume = 48;  // of MIX_MAX_VOLUME (128): effect peaks 0.13 - 0.17 of full scale

  ~Effects() { shutdown(); }

  // call after the music player has started (it may already have opened the audio device)
  bool init()
  {
    int rate = 0, channels = 0;
    Uint16 format = 0;
    if (Mix_QuerySpec(&rate, &format, &channels) == 0) {
      if (SDL_WasInit(SDL_INIT_AUDIO) == 0 && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return fail("no audio subsystem");
      if (Mix_OpenAudioDevice(44100, AUDIO_S16SYS, 2, 1024, nullptr, 0) != 0) return fail(Mix_GetError());
      m_opened_device = true;
      Mix_QuerySpec(&rate, &format, &channels);
    }
    if (format != AUDIO_S16SYS || channels < 1 || channels > 2 || rate <= 0) return fail("unsupported mixer format");
    m_rate = rate;
    m_channels = channels;
    Mix_AllocateChannels(8);

    make(m_checkpoint, 0.75f, [&](float t) { return chime(t); });
    make(m_boost, 1.5f, [&](float t) { return whoosh(t); });
    make(m_complete, 2.2f, [&](float t) { return arpeggio(t); });
    m_ready = m_checkpoint.chunk && m_boost.chunk && m_complete.chunk;
    std::printf("sfx: procedural checkpoint / boost / completion sounds ready (%d Hz)\n", m_rate);
    return m_ready;
  }

  void checkpoint() { play(m_checkpoint); }
  void boost() { play(m_boost); }
  void complete() { play(m_complete); }

  void shutdown()
  {
    if (m_ready) Mix_HaltChannel(-1);
    for (Sound* s : {&m_checkpoint, &m_boost, &m_complete}) {
      if (s->chunk) Mix_FreeChunk(s->chunk);
      s->chunk = nullptr;
    }
    if (m_opened_device) Mix_CloseAudio();
    m_opened_device = false;
    m_ready = false;
  }

 private:
  struct Sound {
    std::vector<int16_t> pcm;
    Mix_Chunk* chunk = nullptr;
  };
  Sound m_checkpoint, m_boost, m_complete;
  bool m_ready = false, m_opened_device = false;
  int m_rate = 44100, m_channels = 2;
  uint32_t m_noise = 0x12345678u;

  bool fail(const char* why)
  {
    std::printf("sfx: sound effects disabled (%s)\n", why);
    return false;
  }

  void play(Sound& s)
  {
    if (m_ready && s.chunk) Mix_PlayChannel(-1, s.chunk, 0);
  }

  template <class F>
  void make(Sound& s, float seconds, F&& generator)
  {
    const int frames = static_cast<int>(seconds * m_rate);
    s.pcm.resize(static_cast<size_t>(frames) * m_channels);
    for (int i = 0; i < frames; i++) {
      float v = generator(static_cast<float>(i) / m_rate);
      // 5 ms fade at the end against clicks
      v *= std::min(1.0f, (frames - i) / (0.005f * m_rate));
      const int16_t sample = static_cast<int16_t>(std::clamp(v, -1.0f, 1.0f) * 32767.0f);
      for (int c = 0; c < m_channels; c++) s.pcm[static_cast<size_t>(i) * m_channels + c] = sample;
    }
    s.chunk =
        Mix_QuickLoad_RAW(reinterpret_cast<Uint8*>(s.pcm.data()), static_cast<Uint32>(s.pcm.size() * sizeof(int16_t)));
    if (s.chunk) Mix_VolumeChunk(s.chunk, volume);
  }

  static float bell(float t, float freq)
  {
    if (t < 0.0f) return 0.0f;
    const float k = 2.0f * 3.14159265f * freq * t;
    const float attack = std::min(1.0f, t / 0.004f);
    return attack * (std::sin(k) * std::exp(-t * 6.0f) + 0.35f * std::sin(2.0f * k) * std::exp(-t * 11.0f) +
                     0.12f * std::sin(3.01f * k) * std::exp(-t * 16.0f));
  }

  float chime(float t) { return 0.26f * (0.8f * bell(t, 1318.5f) + bell(t - 0.075f, 1975.5f)); }

  float arpeggio(float t)
  {
    const float notes[] = {1046.5f, 1318.5f, 1568.0f, 2093.0f};
    float v = 0.0f;
    for (int i = 0; i < 4; i++) v += bell(t - i * 0.11f, notes[i]) * (i == 3 ? 1.1f : 0.8f);
    return 0.2f * v;
  }

  // band-limited noise (one-pole low-pass with a sweeping cut-off) + a low rising tone
  float m_lp = 0.0f, m_lp2 = 0.0f, m_phase = 0.0f;
  float whoosh(float t)
  {
    if (t == 0.0f) m_lp = m_lp2 = m_phase = 0.0f;
    m_noise = m_noise * 1664525u + 1013904223u;
    const float white = static_cast<float>(m_noise >> 8) / 8388608.0f - 1.0f;
    const float sweep = std::sin(3.14159265f * std::min(t / 1.3f, 1.0f));  // 0 -> 1 -> 0
    const float cutoff = 250.0f + 2200.0f * sweep;
    const float a = 1.0f - std::exp(-2.0f * 3.14159265f * cutoff / m_rate);
    m_lp += (white - m_lp) * a;
    m_lp2 += (m_lp - m_lp2) * a;
    const float freq = 70.0f + 70.0f * std::min(t / 0.6f, 1.0f);
    m_phase += 2.0f * 3.14159265f * freq / m_rate;
    const float env = std::min(1.0f, t / 0.12f) * std::exp(-std::max(t - 0.3f, 0.0f) * 2.6f);
    return 0.6f * env * (0.55f * m_lp2 * 2.0f + 0.25f * std::sin(m_phase));
  }
};

}  // namespace sfx
